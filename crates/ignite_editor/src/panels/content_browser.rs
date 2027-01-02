#![allow(dead_code)]

//! Project asset browser, including folder navigation and asset actions.

use std::cell::{Cell, RefCell};
use std::collections::{HashMap, HashSet};
use std::path::{Path, PathBuf};
use std::rc::Rc;
use std::time::Duration;

use std::sync::Arc;

use gpui::{
    App, Bounds, ClipboardItem, Context, Entity, EntityId, FocusHandle, IntoElement, MouseButton,
    MouseDownEvent, MouseMoveEvent, MouseUpEvent, ObjectFit, ParentElement, Pixels, Point,
    RenderImage, ScrollHandle, Styled, UniformListScrollHandle, Window, canvas, div, img,
    prelude::*, px, uniform_list,
};

use crate::engine::EngineBridge;
use crate::panels::asset_importer::AssetImporterState;
use crate::panels::inspector::InspectorTarget;
use crate::selection::SelectionState;
use crate::ui::context_menu::MenuItem;
use crate::ui::controls::{ButtonSize, ButtonVariant, icon_button, ui_button};
use crate::ui::icons::{Icon, lucide_icon};
use crate::ui::modal::ModalState;
use crate::ui::overlay::{
    EditorViewKind, OverlayState, notify_asset_drag_targets, notify_editor_views,
    notify_overlay_views, notify_scene_views, register_editor_view, unregister_editor_view,
};
use crate::ui::panel_layout::panel_header;

use crate::ui::popover::{
    PopoverPlacement, TriggerBoundsMap, get_trigger_bounds, new_trigger_bounds_map,
    track_trigger_bounds,
};
use crate::ui::scrollbar::{horizontal_toolbar_scroll, uniform_list_scrollbar};
use crate::ui::text_input::TextInput;
use crate::ui::theme::{
    ACCENT_ANIMATION, ACCENT_AUDIO, ACCENT_FOLDER, ACCENT_MATERIAL, ACCENT_PREFAB,
    ACCENT_SCRIPT_CS, ACCENT_SCRIPT_LUA, ACCENT_SKELETAL_MESH, ACCENT_SKELETON, ACCENT_SOURCE_MESH,
    ACCENT_STATIC_MESH, ACCENT_UNKNOWN_FILES, ACCENT_WIDGET, BORDER_STRONG, BORDER_SUBTLE, BTN_BG,
    FONT_UI, PANEL_BG, PRIMARY_BG, PRIMARY_FG, RADIUS_MD, RADIUS_SM, RADIUS_XS,
    STATUS_WARNING, SURFACE, TEXT, TEXT_MUTED, TEXT_SECONDARY, c, c_alpha, font_xs,
};
use crate::ui::tooltip::TooltipExt;
use crate::ui::tree_view::{DropPosition, TreeCallbacks, TreeRow, TreeState, render_tree_view};

/// Multi-select asset category filter shown in the Content Browser toolbar & chip bar.
#[derive(Clone, Copy, Debug, PartialEq, Eq, Hash)]
pub enum AssetFilterCategory {
    Scenes,
    Materials,
    Meshes,
    Textures,
    CSharpScripts,
    LuaScripts,
    Animations,
    Prefabs,
    Input,
    Vfx,
    Audio,
    Widgets,
    Terrain,
    Folders,
}

impl AssetFilterCategory {
    /// Ordered list of all filter categories.
    pub const ALL: [AssetFilterCategory; 14] = [
        AssetFilterCategory::Scenes,
        AssetFilterCategory::Materials,
        AssetFilterCategory::Meshes,
        AssetFilterCategory::Textures,
        AssetFilterCategory::CSharpScripts,
        AssetFilterCategory::LuaScripts,
        AssetFilterCategory::Animations,
        AssetFilterCategory::Prefabs,
        AssetFilterCategory::Input,
        AssetFilterCategory::Vfx,
        AssetFilterCategory::Audio,
        AssetFilterCategory::Widgets,
        AssetFilterCategory::Terrain,
        AssetFilterCategory::Folders,
    ];

    /// Display label for menus and chips.
    pub fn label(self) -> &'static str {
        match self {
            AssetFilterCategory::Scenes => "Scenes",
            AssetFilterCategory::Materials => "Materials",
            AssetFilterCategory::Meshes => "Meshes",
            AssetFilterCategory::Textures => "Textures",
            AssetFilterCategory::CSharpScripts => "C# Scripts",
            AssetFilterCategory::LuaScripts => "Lua Scripts",
            AssetFilterCategory::Animations => "Animations",
            AssetFilterCategory::Prefabs => "Prefabs",
            AssetFilterCategory::Input => "Input",
            AssetFilterCategory::Vfx => "VFX",
            AssetFilterCategory::Audio => "Audio",
            AssetFilterCategory::Widgets => "UI Widgets",
            AssetFilterCategory::Terrain => "Terrain",
            AssetFilterCategory::Folders => "Folders",
        }
    }

    /// Semantic accent color for chip dot & borders.
    pub fn accent(self) -> u32 {
        match self {
            AssetFilterCategory::Scenes => ACCENT_PREFAB,
            AssetFilterCategory::Materials => ACCENT_MATERIAL,
            AssetFilterCategory::Meshes => ACCENT_STATIC_MESH,
            AssetFilterCategory::Textures => ACCENT_MATERIAL,
            AssetFilterCategory::CSharpScripts => ACCENT_SCRIPT_CS,
            AssetFilterCategory::LuaScripts => ACCENT_SCRIPT_LUA,
            AssetFilterCategory::Animations => ACCENT_ANIMATION,
            AssetFilterCategory::Prefabs => ACCENT_PREFAB,
            AssetFilterCategory::Input => crate::ui::theme::ACCENT_CAMERA,
            AssetFilterCategory::Vfx => STATUS_WARNING,
            AssetFilterCategory::Audio => ACCENT_AUDIO,
            AssetFilterCategory::Widgets => ACCENT_WIDGET,
            AssetFilterCategory::Terrain => crate::ui::theme::ACCENT_ENVIRONMENT,
            AssetFilterCategory::Folders => ACCENT_FOLDER,
        }
    }

    fn matches(self, entry: &AssetEntry) -> bool {
        if self == AssetFilterCategory::Folders {
            return entry.is_dir;
        }
        if entry.is_dir {
            return false;
        }
        let ext = entry
            .path
            .extension()
            .map(|s| s.to_string_lossy().to_ascii_lowercase())
            .unwrap_or_default();
        match self {
            AssetFilterCategory::Scenes => ext == "ixscene",
            AssetFilterCategory::Materials => matches!(ext.as_str(), "ixmat" | "ixmat2d"),
            AssetFilterCategory::Meshes => {
                matches!(ext.as_str(), "mesh" | "skmesh")
            }
            AssetFilterCategory::Textures => {
                matches!(ext.as_str(), "png" | "jpg" | "jpeg" | "tga" | "hdr" | "exr" | "dds")
            }
            AssetFilterCategory::CSharpScripts => ext == "cs",
            AssetFilterCategory::LuaScripts => ext == "lua",
            AssetFilterCategory::Animations => matches!(
                ext.as_str(),
                "ixanim" | "ixanimctrl" | "ac" | "ac2d" | "anim2d" | "bsp" | "mtg" | "ixblend" | "ixmontage" | "ixskel" | "ixloco" | "ixsp"
            ),
            AssetFilterCategory::Prefabs => ext == "ixprefab",
            AssetFilterCategory::Input => matches!(ext.as_str(), "ixinputaction" | "ixinputctx" | "ixinput"),
            AssetFilterCategory::Vfx => matches!(ext.as_str(), "efk" | "efkefc" | "ixvfx"),
            AssetFilterCategory::Audio => matches!(ext.as_str(), "wav" | "ogg" | "mp3" | "ixcue" | "ixmixer" | "ixsurface"),
            AssetFilterCategory::Widgets => matches!(
                ext.as_str(),
                "ixwdgt" | "wdgt" | "rml" | "rcss" | "html" | "htm" | "css"
            ),
            AssetFilterCategory::Terrain => matches!(ext.as_str(), "ixterrain" | "terrain" | "ter"),
            AssetFilterCategory::Folders => false,
        }
    }
}

#[derive(Clone, Debug)]
struct AssetEntry {
    name: String,
    path: PathBuf,
    is_dir: bool,
    search_key: String,
    tag: &'static str,
    icon: Icon,
    accent: u32,
    handle: u64,
    size_label: String,
    type_label: String,
    tooltip_text: String,
}

/// Project asset browser with navigation, import, and file-management actions.
pub struct ContentBrowserPanel {
    entity_id: Option<EntityId>,
    engine: Rc<RefCell<EngineBridge>>,
    inspector_target: Rc<RefCell<InspectorTarget>>,
    asset_details_path: Rc<RefCell<Option<PathBuf>>>,
    overlay: Rc<RefCell<OverlayState>>,
    importer_state: Option<Rc<RefCell<AssetImporterState>>>,
    root_dir: Option<PathBuf>,
    current_dir: Option<PathBuf>,
    nav_back: Vec<PathBuf>,
    nav_forward: Vec<PathBuf>,
    selected_path: Option<PathBuf>,
    selection: SelectionState<PathBuf>,
    entries: Vec<AssetEntry>,
    path_to_handle: HashMap<String, u64>,
    recursive: bool,
    thumb_size: u8,
    pub active_filters: HashSet<AssetFilterCategory>,
    show_hidden_folders: bool,
    tree_state: Rc<RefCell<TreeState>>,
    folder_tree_rows: Vec<TreeRow>,
    folder_tree_map: HashMap<u64, PathBuf>,
    folder_tree_dirty: bool,
    grid_scroll_handle: UniformListScrollHandle,
    grid_bounds: Rc<RefCell<Bounds<Pixels>>>,
    folder_tree_bounds: Rc<RefCell<Bounds<Pixels>>>,
    folder_tile_bounds: Rc<RefCell<HashMap<PathBuf, Bounds<Pixels>>>>,
    tree_width: f32,
    tree_resizing: bool,
    tree_resize_last_x: f32,
    pending_drag_tile: Option<(PathBuf, Point<Pixels>, Icon, String)>,
    pending_reveal_scroll: Option<PathBuf>,
    trigger_bounds: TriggerBoundsMap,
    search_input: Option<Entity<TextInput>>,
    search_query: String,
    search_generation: Rc<Cell<u64>>,
    needs_rescan: Rc<RefCell<bool>>,
    on_open_asset: Option<Rc<dyn Fn(u64, &mut Window, &mut App)>>,
    on_open_script: Option<Rc<dyn Fn(PathBuf, &mut Window, &mut App)>>,
    on_open_batch_edit: Option<Rc<dyn Fn(Vec<PathBuf>, &mut Window, &mut App)>>,
    last_scene_rev: u64,
    scene_thumb_wait: u8,
    pending_thumb_poll: bool,
    toolbar_scroll_handle: ScrollHandle,
    allow_thumb_poll: bool,
    panel_focus_handle: Option<FocusHandle>,
    last_visible_paths: Rc<RefCell<Vec<PathBuf>>>,
}

impl ContentBrowserPanel {
    /// Creates a browser rooted at the active project directory.
    pub fn new(
        engine: Rc<RefCell<EngineBridge>>,
        inspector_target: Rc<RefCell<InspectorTarget>>,
    ) -> Self {
        let mut panel = Self {
            entity_id: None,
            engine,
            inspector_target,
            asset_details_path: Rc::new(RefCell::new(None)),
            overlay: Rc::new(RefCell::new(OverlayState::default())),
            importer_state: None,
            root_dir: None,
            current_dir: None,
            nav_back: Vec::new(),
            nav_forward: Vec::new(),
            selected_path: None,
            selection: SelectionState::default(),
            entries: Vec::new(),
            path_to_handle: HashMap::new(),
            recursive: false,
            thumb_size: 1,
            active_filters: HashSet::new(),
            show_hidden_folders: false,
            tree_state: Rc::new(RefCell::new(TreeState::default())),
            folder_tree_rows: Vec::new(),
            folder_tree_map: HashMap::new(),
            folder_tree_dirty: true,
            grid_scroll_handle: UniformListScrollHandle::new(),
            grid_bounds: Rc::new(RefCell::new(Bounds::default())),
            folder_tree_bounds: Rc::new(RefCell::new(Bounds::default())),
            folder_tile_bounds: Rc::new(RefCell::new(HashMap::new())),
            tree_width: 192.0,
            tree_resizing: false,
            tree_resize_last_x: 0.0,
            pending_drag_tile: None,
            pending_reveal_scroll: None,
            trigger_bounds: new_trigger_bounds_map(),
            search_input: None,
            search_query: String::new(),
            search_generation: Rc::new(Cell::new(0)),
            needs_rescan: Rc::new(RefCell::new(false)),
            on_open_asset: None,
            on_open_script: None,
            on_open_batch_edit: None,
            last_scene_rev: 0,
            scene_thumb_wait: 0,
            pending_thumb_poll: false,
            toolbar_scroll_handle: ScrollHandle::new(),
            allow_thumb_poll: true,
            panel_focus_handle: None,
            last_visible_paths: Rc::new(RefCell::new(Vec::new())),
        };
        panel.sync_project_root();
        panel
    }

    /// Enables or disables polling for GPU thumbnail updates.
    pub fn set_allow_thumb_poll(&mut self, allow: bool) {
        self.allow_thumb_poll = allow;
    }

    /// Connects the browser to shared overlay state.
    pub fn set_overlay(&mut self, overlay: Rc<RefCell<OverlayState>>) {
        self.overlay = overlay;
    }

    /// Shares the selected asset path with the Inspector's details section.
    pub fn set_asset_details_path(&mut self, path: Rc<RefCell<Option<PathBuf>>>) {
        self.asset_details_path = path;
    }

    /// Sets the callback used to open a selected asset.
    pub fn set_on_open_asset(&mut self, cb: Rc<dyn Fn(u64, &mut Window, &mut App)>) {
        self.on_open_asset = Some(cb);
    }

    pub fn set_on_open_script(&mut self, cb: Rc<dyn Fn(PathBuf, &mut Window, &mut App)>) {
        self.on_open_script = Some(cb);
    }

    /// Sets the callback used to open the dedicated Batch Asset Editor window for selected paths.
    pub fn set_on_open_batch_edit(&mut self, cb: Rc<dyn Fn(Vec<PathBuf>, &mut Window, &mut App)>) {
        self.on_open_batch_edit = Some(cb);
    }

    /// Connects the shared asset importer state to this browser.
    pub fn set_importer(&mut self, importer: Rc<RefCell<AssetImporterState>>) {
        self.importer_state = Some(importer);
    }

    /// Navigates to the directory containing an absolute asset path and reveals it.
    pub fn reveal_asset_path(&mut self, abs_path: PathBuf, cx: &mut Context<Self>) {
        self.search_generation
            .set(self.search_generation.get().wrapping_add(1));
        self.search_query.clear();
        if let Some(inp) = self.search_input.clone() {
            inp.update(cx, |ti, cx| {
                ti.set_value("");
                cx.notify();
            });
        }
        self.recursive = false;
        let target_dir = if abs_path.is_dir() {
            abs_path.clone()
        } else {
            abs_path
                .parent()
                .map(|p| p.to_path_buf())
                .unwrap_or_else(|| abs_path.clone())
        };
        if let Some(root) = &self.root_dir {
            let mut st = self.tree_state.borrow_mut();
            let mut cur = target_dir.as_path();
            loop {
                st.collapsed.remove(&path_hash(cur));
                if cur == root {
                    break;
                }
                let Some(parent) = cur.parent() else {
                    break;
                };
                cur = parent;
            }
            st.selected.clear();
            st.selected.insert(path_hash(&target_dir));
        }
        self.navigate_to(target_dir);
        self.selection.set_single(Some(abs_path.clone()));
        self.selected_path = Some(abs_path.clone());
        *self.asset_details_path.borrow_mut() = Some(abs_path.clone());
        self.pending_reveal_scroll = Some(abs_path);
        self.folder_tree_dirty = true;
        self.rescan();
        notify_editor_views(EditorViewKind::Inspector, cx);
        cx.notify();
    }

    /// Changes the current directory and records the navigation history.
    pub fn navigate_to(&mut self, dir: PathBuf) {
        if self.current_dir.as_ref() == Some(&dir) {
            return;
        }
        if let Some(cur) = self.current_dir.take() {
            self.nav_back.push(cur);
            if self.nav_back.len() > 32 {
                self.nav_back.remove(0);
            }
        }
        self.nav_forward.clear();
        self.current_dir = Some(dir);
        self.selection.clear();
        self.selected_path = None;
        self.rescan();
    }

    /// Navigates to the preceding directory in the browser history.
    pub fn go_back(&mut self) {
        if let Some(prev) = self.nav_back.pop() {
            if let Some(cur) = self.current_dir.take() {
                self.nav_forward.push(cur);
            }
            self.current_dir = Some(prev);
            self.selection.clear();
            self.selected_path = None;
            self.rescan();
        }
    }

    /// Navigates to the next directory in the browser history.
    pub fn go_forward(&mut self) {
        if let Some(next) = self.nav_forward.pop() {
            if let Some(cur) = self.current_dir.take() {
                self.nav_back.push(cur);
            }
            self.current_dir = Some(next);
            self.selection.clear();
            self.selected_path = None;
            self.rescan();
        }
    }

    /// Returns focus targets exposed by this panel.
    pub fn focus_handles(&self, cx: &App) -> Vec<FocusHandle> {
        let mut out = Vec::with_capacity(2);
        if let Some(fh) = &self.panel_focus_handle {
            out.push(fh.clone());
        }
        if let Some(e) = &self.search_input {
            out.push(e.read(cx).focus_handle.clone());
        }
        out
    }

    fn ensure_search(&mut self, cx: &mut Context<Self>) -> Entity<TextInput> {
        if let Some(ent) = &self.search_input {
            return ent.clone();
        }
        let view = cx.entity().downgrade();
        let search_generation = self.search_generation.clone();
        let ent = cx.new(|cx| {
            TextInput::new("Search assets...", cx)
                .with_leading_icon(Icon::Search)
                .with_clearable(true)
                .with_compact(true)
                .on_change_with_context(move |value, _, cx| {
                    let generation = search_generation.get().wrapping_add(1);
                    search_generation.set(generation);
                    let query = value.trim().to_ascii_lowercase();
                    let search_generation = search_generation.clone();
                    let view = view.clone();
                    cx.spawn(async move |_, cx| {
                        cx.background_executor()
                            .timer(Duration::from_millis(120))
                            .await;
                        if search_generation.get() != generation {
                            return;
                        }
                        let _ = view.update(cx, |this, cx| {
                            if this.search_query != query {
                                this.search_query = query;
                                cx.notify();
                            }
                        });
                    })
                    .detach();
                })
        });
        self.search_input = Some(ent.clone());
        ent
    }

    /// Reconciles the browser root with `{project_directory}` so both `Assets/` and `Scripts/` are visible.
    pub fn sync_project_root(&mut self) {
        let next_root = {
            let eng = self.engine.borrow();
            eng.project_directory()
                .or_else(|| eng.project_asset_directory())
                .map(PathBuf::from)
        };
        if next_root != self.root_dir {
            self.root_dir = next_root.clone();
            self.current_dir = next_root;
            self.selected_path = None;
            self.selection.clear();
            self.folder_tree_dirty = true;
            self.rescan();
        }
    }

    /// Returns the active root directory (`{project_directory}`).
    pub fn root_dir(&self) -> Option<&Path> {
        self.root_dir.as_deref()
    }

    /// Toggles an asset category filter chip on or off.
    pub fn toggle_filter(&mut self, cat: AssetFilterCategory) {
        if !self.active_filters.remove(&cat) {
            self.active_filters.insert(cat);
        }
    }

    /// Clears all active asset type filters.
    pub fn reset_filters(&mut self) {
        self.active_filters.clear();
    }

    /// Controls visibility of internal build/IDE clutter folders and root project metadata files.
    pub fn set_show_hidden_folders(&mut self, show: bool) {
        if self.show_hidden_folders != show {
            self.show_hidden_folders = show;
            self.folder_tree_dirty = true;
            self.rescan();
        }
    }

    /// Returns how many entries pass the current search query and asset type filters.
    pub fn filtered_entries_count(&self) -> usize {
        self.entries
            .iter()
            .filter(|e| self.matches_filters(e, &self.search_query))
            .count()
    }

    fn matches_filters(&self, entry: &AssetEntry, query: &str) -> bool {
        if !query.is_empty() && !entry.search_key.contains(query) {
            return false;
        }
        if !self.active_filters.is_empty() {
            return self.active_filters.iter().any(|f| f.matches(entry));
        }
        true
    }

    /// Returns the number of entries in the current directory listing.
    pub fn entry_count(&self) -> usize {
        self.entries.len()
    }

    /// Rescans the current directory and refreshes the browser entries.
    pub fn rescan(&mut self) {
        self.entries.clear();
        self.path_to_handle.clear();
        self.folder_tree_dirty = true;
        self.allow_thumb_poll = true;

        let reg_entries = self.engine.borrow().asset_registry_entries();
        let mut handle_to_type: HashMap<u64, String> = HashMap::with_capacity(reg_entries.len());
        for item in &reg_entries {
            self.path_to_handle
                .insert(item.norm_path.clone(), item.handle);
            handle_to_type.insert(item.handle, item.asset_type.clone());
        }
        let Some(dir) = self.current_dir.clone() else {
            return;
        };
        let is_project_root = self.root_dir.as_ref() == Some(&dir);
        let mut items: Vec<AssetEntry> = Vec::new();
        collect_entries_in_dir(
            &dir,
            self.recursive,
            self.show_hidden_folders,
            is_project_root,
            &mut items,
        );
        for item in &mut items {
            if item.is_dir {
                item.handle = 0;
                item.size_label = "Folder".to_string();
                item.type_label = "Folder".to_string();
            } else {
                let h = self.resolve_handle_for_path(&item.path);
                item.handle = h;
                let bytes = std::fs::metadata(&item.path).map(|m| m.len()).unwrap_or(0);
                item.size_label = format_file_size(bytes);
                item.type_label = if h != 0 {
                    handle_to_type
                        .get(&h)
                        .cloned()
                        .unwrap_or_else(|| item.tag.to_string())
                } else {
                    item.tag.to_string()
                };
            }
            item.tooltip_text = format!(
                "{}\nType: {}\nSize: {}\nPath: {}",
                item.name,
                item.type_label,
                item.size_label,
                item.path.display()
            );
        }
        items.sort_by(|a, b| {
            b.is_dir.cmp(&a.is_dir).then_with(|| {
                a.name
                    .to_ascii_lowercase()
                    .cmp(&b.name.to_ascii_lowercase())
            })
        });
        self.entries = items;
        let visible_paths: HashSet<PathBuf> = self
            .entries
            .iter()
            .map(|entry| entry.path.clone())
            .collect();
        self.selection.retain(|path| visible_paths.contains(path));
        self.selected_path = self.selection.primary().cloned();
    }

    fn resolve_handle_for_path(&self, path: &Path) -> u64 {
        let norm = path
            .to_string_lossy()
            .replace('\\', "/")
            .to_ascii_lowercase();
        if let Some(root) = &self.root_dir {
            if let Ok(rel) = path.strip_prefix(root) {
                let rel_norm = rel
                    .to_string_lossy()
                    .replace('\\', "/")
                    .to_ascii_lowercase();
                if let Some(&h) = self.path_to_handle.get(&rel_norm) {
                    return h;
                }
            }
            if let Some(assets_parent) = root.parent() {
                if let Ok(rel) = path.strip_prefix(assets_parent) {
                    let rel_norm = rel
                        .to_string_lossy()
                        .replace('\\', "/")
                        .to_ascii_lowercase();
                    if let Some(&h) = self.path_to_handle.get(&rel_norm) {
                        return h;
                    }
                }
            }
        }
        for (k, &h) in &self.path_to_handle {
            if norm.ends_with(k) {
                return h;
            }
        }
        0
    }

    /// Reports whether thumbnail generation or polling still has pending work.
    pub fn has_pending_thumbnails(&self) -> bool {
        self.pending_thumb_poll
    }

    fn get_or_poll_thumbnail(&mut self, handle: u64) -> Option<Arc<RenderImage>> {
        if handle == 0 {
            return None;
        }
        let eng = self.engine.borrow();
        let img = eng.get_or_poll_thumbnail(handle);
        if img.is_none() && eng.has_pending_thumbnails() {
            self.pending_thumb_poll = true;
        }
        img
    }

    fn ensure_folder_tree_cache(&mut self) {
        if !self.folder_tree_dirty {
            return;
        }
        self.folder_tree_dirty = false;
        let (rows, map) = self.collect_folder_tree_rows();
        self.folder_tree_rows = rows;
        self.folder_tree_map = map;
    }

    fn collect_folder_tree_rows(&self) -> (Vec<TreeRow>, HashMap<u64, PathBuf>) {
        let mut rows = Vec::new();
        let mut map = HashMap::new();
        let Some(root) = &self.root_dir else {
            return (rows, map);
        };
        let root_label = self
            .engine
            .borrow()
            .project_name()
            .unwrap_or_else(|| "Project".to_string());
        let collapsed = &self.tree_state.borrow().collapsed;
        scan_dir_recursive(
            root,
            root_label,
            0,
            self.show_hidden_folders,
            collapsed,
            &mut rows,
            &mut map,
        );
        (rows, map)
    }

    /// Opens a prompt for creating a folder in the current directory.
    pub fn open_new_folder_modal(
        parent_dir: PathBuf,
        engine: Rc<RefCell<EngineBridge>>,
        overlay: Rc<RefCell<OverlayState>>,
        needs_rescan: Rc<RefCell<bool>>,
        on_created: Option<Rc<dyn Fn(PathBuf, &mut App)>>,
        cx: &mut App,
    ) {
        let modal = ModalState::prompt(
            "New Folder",
            "Create folder inside the selected directory:",
            "Folder name",
            "NewFolder",
            "Create",
            move |name, _, cx| {
                let clean = name.trim();
                if !clean.is_empty() {
                    let target = parent_dir.join(clean);
                    if std::fs::create_dir_all(&target).is_ok() {
                        engine.borrow().asset_manager_refresh();
                        *needs_rescan.borrow_mut() = true;
                        if let Some(cb) = &on_created {
                            cb(target.clone(), cx);
                        }
                        notify_editor_views(EditorViewKind::ContentBrowser, cx);
                        notify_editor_views(EditorViewKind::AssetRegistry, cx);
                    }
                }
                notify_overlay_views(cx);
            },
            cx,
        );
        overlay.borrow_mut().open_modal(modal);
        notify_overlay_views(cx);
    }

    /// Opens a prompt for renaming the selected asset or folder.
    pub fn open_rename_asset_modal(
        path: PathBuf,
        engine: Rc<RefCell<EngineBridge>>,
        overlay: Rc<RefCell<OverlayState>>,
        needs_rescan: Rc<RefCell<bool>>,
        cx: &mut App,
    ) {
        let cur_name = path
            .file_name()
            .map(|s| s.to_string_lossy().into_owned())
            .unwrap_or_default();
        let modal = ModalState::prompt(
            "Rename Asset",
            "Enter a new file or folder name:",
            "Name",
            cur_name,
            "Rename",
            move |next_name, _, cx| {
                let clean = next_name.trim();
                if !clean.is_empty() {
                    if let Some(parent) = path.parent() {
                        let dst = parent.join(clean);
                        let renamed = {
                            let eng = engine.borrow();
                            if eng.is_initialized() {
                                eng.rename_path(&path, &dst)
                            } else if std::fs::rename(&path, &dst).is_ok() {
                                eng.asset_manager_refresh();
                                true
                            } else {
                                false
                            }
                        };
                        if renamed {
                            *needs_rescan.borrow_mut() = true;
                            notify_editor_views(EditorViewKind::ContentBrowser, cx);
                            notify_editor_views(EditorViewKind::AssetRegistry, cx);
                        }
                    }
                }
                notify_overlay_views(cx);
            },
            cx,
        );
        overlay.borrow_mut().open_modal(modal);
        notify_overlay_views(cx);
    }

    /// Opens a confirmation prompt before deleting a single item.
    pub fn open_delete_asset_modal(
        path: PathBuf,
        _is_dir: bool,
        engine: Rc<RefCell<EngineBridge>>,
        overlay: Rc<RefCell<OverlayState>>,
        needs_rescan: Rc<RefCell<bool>>,
        cx: &mut App,
    ) {
        Self::open_delete_assets_modal(vec![path], engine, overlay, needs_rescan, None, cx);
    }

    /// Opens a confirmation prompt before deleting one or more selected items.
    pub fn open_delete_assets_modal(
        paths: Vec<PathBuf>,
        engine: Rc<RefCell<EngineBridge>>,
        overlay: Rc<RefCell<OverlayState>>,
        needs_rescan: Rc<RefCell<bool>>,
        on_done: Option<Rc<dyn Fn(&mut App)>>,
        cx: &mut App,
    ) {
        let targets = normalize_selected_paths(paths);
        if targets.is_empty() {
            return;
        }

        // Collect handles for all targets (including assets nested inside targeted folders)
        let mut target_handles: Vec<u64> = Vec::new();
        let mut seen_handles: HashSet<u64> = HashSet::new();
        let registry_entries = engine.borrow().asset_registry_entries();
        let proj_dir_norm = engine
            .borrow()
            .project_directory()
            .map(|s| s.replace('\\', "/").to_ascii_lowercase().trim_end_matches('/').to_string())
            .unwrap_or_default();

        for path in &targets {
            if path.is_dir() {
                let abs_norm = path
                    .to_string_lossy()
                    .replace('\\', "/")
                    .to_ascii_lowercase()
                    .trim_end_matches('/')
                    .to_string();
                let rel_norm = if !proj_dir_norm.is_empty() {
                    abs_norm
                        .strip_prefix(&proj_dir_norm)
                        .map(|s| s.trim_start_matches('/').to_string())
                } else {
                    None
                };
                for e in &registry_entries {
                    if e.handle == 0 {
                        continue;
                    }
                    let ep = e.norm_path.trim_start_matches('/');
                    let matched = rel_norm.as_deref().is_some_and(|r| {
                        ep == r || ep.starts_with(&format!("{r}/"))
                    });
                    if matched && seen_handles.insert(e.handle) {
                        target_handles.push(e.handle);
                    }
                }
            } else if let Some((h, _)) = engine.borrow().asset_handle_by_path(&path.to_string_lossy()) {
                if h != 0 && seen_handles.insert(h) {
                    target_handles.push(h);
                }
            }
        }

        let refs_json = engine.borrow().find_asset_references(&target_handles);
        let total_refs = refs_json
            .get("totalReferences")
            .and_then(|v| v.as_u64())
            .unwrap_or(0);
        let ref_items: Vec<serde_json::Value> = refs_json
            .get("items")
            .and_then(|v| v.as_array())
            .cloned()
            .unwrap_or_default();

        let (title, body, confirm_label, custom_body): (
            String,
            String,
            &'static str,
            Option<Rc<dyn Fn(&mut Window, &mut App) -> gpui::AnyElement>>,
        ) = if total_refs > 0 && !ref_items.is_empty() {
            let ref_count_targets = ref_items.len();
            let title = if targets.len() == 1 {
                "Warning: Asset In Use".to_string()
            } else {
                "Warning: Assets In Use".to_string()
            };
            let body = format!(
                "{ref_count_targets} selected asset(s) are still referenced by {total_refs} other asset(s) or scene entity(s). Deleting them will leave broken references."
            );
            let rows_data: Vec<(String, Vec<String>, usize)> = ref_items
                .iter()
                .map(|it| {
                    let t_name = it
                        .get("name")
                        .and_then(|v| v.as_str())
                        .unwrap_or("Asset")
                        .to_string();
                    let by = it
                        .get("referencedBy")
                        .and_then(|v| v.as_array())
                        .cloned()
                        .unwrap_or_default();
                    let total_by = by.len();
                    let shown: Vec<String> = by
                        .iter()
                        .take(6)
                        .map(|r| {
                            let rn = r.get("name").and_then(|v| v.as_str()).unwrap_or("Asset");
                            let rt = r.get("type").and_then(|v| v.as_str()).unwrap_or("");
                            if rt.is_empty() {
                                rn.to_string()
                            } else {
                                format!("{rn} ({rt})")
                            }
                        })
                        .collect();
                    (t_name, shown, total_by.saturating_sub(6))
                })
                .collect();

            let cb: Rc<dyn Fn(&mut Window, &mut App) -> gpui::AnyElement> =
                Rc::new(move |_, _| {
                    div()
                        .w_full()
                        .max_h(px(220.0))
                        .p_2()
                        .rounded(px(RADIUS_SM))
                        .bg(c(SURFACE))
                        .border_1()
                        .border_color(c(BORDER_SUBTLE))
                        .overflow_hidden()
                        .flex()
                        .flex_col()
                        .gap_1p5()
                        .children(rows_data.iter().take(10).map(|(t_name, shown, more)| {
                            div()
                                .flex()
                                .flex_col()
                                .gap_0p5()
                                .child(
                                    div()
                                        .flex()
                                        .items_center()
                                        .gap_1p5()
                                        .child(lucide_icon(Icon::TriangleAlert, 12.0, STATUS_WARNING))
                                        .child(
                                            div()
                                                .text_size(font_xs())
                                                .font_weight(gpui::FontWeight::SEMIBOLD)
                                                .text_color(c(TEXT))
                                                .truncate()
                                                .child(t_name.clone()),
                                        ),
                                )
                                .children(shown.iter().map(|r| {
                                    div()
                                        .pl_4()
                                        .text_size(px(10.0))
                                        .text_color(c(TEXT_SECONDARY))
                                        .truncate()
                                        .child(format!("← {r}"))
                                }))
                                .when(*more > 0, |d| {
                                    d.child(
                                        div()
                                            .pl_4()
                                            .text_size(px(10.0))
                                            .text_color(c(TEXT_MUTED))
                                            .child(format!("...and {more} more")),
                                    )
                                })
                        }))
                        .when(rows_data.len() > 10, |d| {
                            d.child(
                                div()
                                    .text_size(px(10.0))
                                    .text_color(c(TEXT_MUTED))
                                    .child(format!("...and {} more referenced asset(s)", rows_data.len() - 10)),
                            )
                        })
                        .into_any_element()
                });
            (title, body, "Delete Anyway", Some(cb))
        } else if targets.len() == 1 {
            let name = targets[0]
                .file_name()
                .map(|s| s.to_string_lossy().into_owned())
                .unwrap_or_default();
            (
                "Delete Asset".to_string(),
                format!("Permanently delete '{name}' from disk?"),
                "Delete",
                None,
            )
        } else {
            let preview: Vec<String> = targets
                .iter()
                .take(5)
                .filter_map(|p| p.file_name().map(|s| s.to_string_lossy().into_owned()))
                .collect();
            let extra = if targets.len() > 5 {
                format!("\n...and {} more", targets.len() - 5)
            } else {
                String::new()
            };
            (
                format!("Delete {} Items", targets.len()),
                format!(
                    "Permanently delete {} selected items from disk?\n{}{}",
                    targets.len(),
                    preview.join(", "),
                    extra
                ),
                "Delete All",
                None,
            )
        };
        let mut modal = ModalState::confirm(
            title,
            body,
            confirm_label,
            true,
            move |_, cx| {
                let mut deleted_any = false;
                for path in &targets {
                    let ok = if path.is_dir() {
                        engine
                            .borrow()
                            .delete_asset_folder(&path.to_string_lossy())
                    } else {
                        let handle_opt = engine
                            .borrow()
                            .asset_handle_by_path(&path.to_string_lossy())
                            .map(|(h, _)| h);
                        if let Some(h) = handle_opt.filter(|&h| h != 0) {
                            engine.borrow().delete_asset(h)
                        } else {
                            let file_ok = std::fs::remove_file(path).is_ok();
                            let meta_path = PathBuf::from(format!("{}.meta", path.display()));
                            if meta_path.exists() {
                                let _ = std::fs::remove_file(meta_path);
                            }
                            file_ok
                        }
                    };
                    if ok {
                        deleted_any = true;
                    }
                }
                if deleted_any {
                    engine.borrow().asset_manager_refresh();
                    *needs_rescan.borrow_mut() = true;
                    if let Some(cb) = &on_done {
                        cb(cx);
                    }
                    notify_editor_views(EditorViewKind::ContentBrowser, cx);
                    notify_editor_views(EditorViewKind::AssetRegistry, cx);
                }
                notify_overlay_views(cx);
            },
        );
        modal.custom_body = custom_body;
        overlay.borrow_mut().open_modal(modal);
        notify_overlay_views(cx);
    }

    /// Renders the directory listing, navigation controls, and asset actions.
    // Content browser navigation and search above the folder tree and asset grid.
    pub fn render_panel(
        &mut self,
        window: &mut Window,
        cx: &mut Context<Self>,
    ) -> impl IntoElement {
        if self.entity_id.is_none() {
            let id = cx.entity_id();
            self.entity_id = Some(id);
            register_editor_view(EditorViewKind::ContentBrowser, id);
        }
        if *self.needs_rescan.borrow() {
            *self.needs_rescan.borrow_mut() = false;
            self.rescan();
        }
        self.sync_project_root();

        if let Some(cur) = &self.current_dir {
            let cur_id = path_hash(cur);
            let mut st = self.tree_state.borrow_mut();
            st.selected.clear();
            st.selected.insert(cur_id);
        }

        let search_ent = self.ensure_search(cx);
        let search_query = self.search_query.clone();

        self.ensure_folder_tree_cache();
        let folder_rows = self.folder_tree_rows.clone();
        let folder_map = Rc::new(self.folder_tree_map.clone());
        let crumbs = self.breadcrumbs();
        let can_up = match (&self.root_dir, &self.current_dir) {
            (Some(r), Some(c)) => c != r,
            _ => false,
        };

        let visible_entries: Vec<AssetEntry> = self
            .entries
            .iter()
            .filter(|e| self.matches_filters(e, &search_query))
            .cloned()
            .collect();

        let selected_paths: HashSet<PathBuf> = self.selection.selected().iter().cloned().collect();
        let view_entity = cx.entity().clone();
        let view_toggle = view_entity.clone();
        let view_collapse = view_entity.clone();
        let view_ctx = view_entity.clone();
        let fmap_select = folder_map.clone();
        let fmap_ctx = folder_map.clone();
        let fmap_drop = folder_map.clone();
        let ov_tree = self.overlay.clone();
        let eng_tree = self.engine.clone();
        let rescan_tree = self.needs_rescan.clone();
        let st_tree_collapse = self.tree_state.clone();
        let current_dir_opt = self.current_dir.clone();
        let root_dir_drop = self.root_dir.clone();
        let folder_tree_bounds_drop = self.folder_tree_bounds.clone();
        let folder_tile_bounds_drop = self.folder_tile_bounds.clone();
        let ov_tree_drop = ov_tree.clone();
        let eng_tree_drop = eng_tree.clone();
        let rescan_tree_drop = rescan_tree.clone();
        let fmap_drop_root = fmap_drop.clone();
        let ov_tree_root = ov_tree.clone();
        let eng_tree_root = eng_tree.clone();
        let rescan_tree_root = rescan_tree.clone();
        let root_dir_drop_root = root_dir_drop.clone();

        let tree_callbacks = TreeCallbacks {
            on_select: Rc::new(move |uid, _, _, _, cx| {
                if let Some(path) = fmap_select.get(&uid).cloned() {
                    view_toggle.update(cx, |cb, cx| {
                        cb.navigate_to(path);
                        cx.notify();
                    });
                }
            }),
            on_toggle_collapse: Rc::new(move |uid, _, cx| {
                let mut st = st_tree_collapse.borrow_mut();
                if !st.collapsed.remove(&uid) {
                    st.collapsed.insert(uid);
                }
                drop(st);
                view_collapse.update(cx, |cb, cx| {
                    cb.folder_tree_dirty = true;
                    cx.notify();
                });
            }),
            on_toggle_visibility: None,
            on_activate: Rc::new(move |uid, _, cx| {
                if let Some(path) = folder_map.get(&uid).cloned() {
                    view_entity.update(cx, |cb, cx| {
                        cb.navigate_to(path);
                        cx.notify();
                    });
                }
            }),
            on_context_menu: Rc::new(move |opt_uid, pos, _window, cx| {
                let target_dir = opt_uid
                    .and_then(|id| fmap_ctx.get(&id).cloned())
                    .or_else(|| current_dir_opt.clone());
                let Some(dir) = target_dir else {
                    return;
                };
                let d_new = dir.clone();
                let d_exp = dir.clone();
                let d_copy = dir.clone();
                let eng_n = eng_tree.clone();
                let eng_r = eng_tree.clone();
                let ov_n = ov_tree.clone();
                let res_n = rescan_tree.clone();
                let res_r = rescan_tree.clone();
                let v_open = view_ctx.clone();
                let items = vec![
                    MenuItem::action("Open Folder", move |_, cx| {
                        let p = dir.clone();
                        v_open.update(cx, |cb, cx| {
                            cb.current_dir = Some(p);
                            cb.rescan();
                            cx.notify();
                        });
                    })
                    .with_icon(Icon::FolderOpen, None),
                    MenuItem::action("New Folder...", move |_, cx| {
                        ContentBrowserPanel::open_new_folder_modal(
                            d_new.clone(),
                            eng_n.clone(),
                            ov_n.clone(),
                            res_n.clone(),
                            None,
                            cx,
                        );
                    })
                    .with_icon(Icon::FolderPlus, None),
                    MenuItem::Separator,
                    MenuItem::action("Open in Explorer", move |_, _| {
                        let _ = std::process::Command::new("explorer").arg(&d_exp).spawn();
                    })
                    .with_icon(Icon::ExternalLink, None),
                    MenuItem::action("Copy Path", move |_, cx| {
                        cx.write_to_clipboard(ClipboardItem::new_string(
                            d_copy.to_string_lossy().into_owned(),
                        ));
                    })
                    .with_icon(Icon::Copy, None),
                    MenuItem::action("Refresh Assets", move |_, cx| {
                        eng_r.borrow().asset_manager_refresh();
                        *res_r.borrow_mut() = true;
                        notify_editor_views(EditorViewKind::ContentBrowser, cx);
                        notify_editor_views(EditorViewKind::AssetRegistry, cx);
                    })
                    .with_icon(Icon::RefreshCw, None),
                ];
                ov_tree.borrow_mut().open_context_menu(pos, items);
                notify_overlay_views(cx);
            }),
            drop_inside_label: "Move/Copy",
            drop_root_label: "Drop into Assets",
            on_drop: Some(Rc::new(
                move |source_ids, target_id, position, window, cx| {
                    let Some(target_path) = fmap_drop.get(&target_id) else {
                        return;
                    };
                    let target_dir = if root_dir_drop.as_ref() == Some(target_path) {
                        target_path.clone()
                    } else {
                        match position {
                            DropPosition::Inside => target_path.clone(),
                            DropPosition::Above | DropPosition::Below => {
                                let Some(parent) = target_path.parent() else {
                                    return;
                                };
                                parent.to_path_buf()
                            }
                        }
                    };
                    let sources =
                        folder_drag_sources(source_ids, &fmap_drop, root_dir_drop.as_deref());
                    open_move_copy_menu(
                        sources,
                        target_dir,
                        eng_tree_drop.clone(),
                        ov_tree_drop.clone(),
                        rescan_tree_drop.clone(),
                        window.mouse_position(),
                        cx,
                    );
                },
            )),
            on_drop_root: Some(Rc::new(move |source_ids, window, cx| {
                let Some(root_dir) = root_dir_drop_root.as_ref() else {
                    return;
                };
                let position = window.mouse_position();
                let target_dir = folder_tile_bounds_drop
                    .borrow()
                    .iter()
                    .find_map(|(path, bounds)| bounds.contains(&position).then(|| path.clone()))
                    .or_else(|| {
                        folder_tree_bounds_drop
                            .borrow()
                            .contains(&position)
                            .then(|| root_dir.clone())
                    });
                let Some(target_dir) = target_dir else {
                    return;
                };
                let sources =
                    folder_drag_sources(source_ids, &fmap_drop_root, root_dir_drop_root.as_deref());
                open_move_copy_menu(
                    sources,
                    target_dir,
                    eng_tree_root.clone(),
                    ov_tree_root.clone(),
                    rescan_tree_root.clone(),
                    window.mouse_position(),
                    cx,
                );
            })),
            on_rename_commit: None,
            on_rename_cancel: None,
        };

        let folder_tree_el = render_tree_view(
            "cb-folder-tree",
            folder_rows.clone(),
            &self.tree_state,
            "No folders.",
            tree_callbacks,
            window,
            cx,
        );

        let cur_dir_bg = self.current_dir.clone();
        let cur_dir_drop = self.current_dir.clone();
        let eng_drop = self.engine.clone();
        let imp_drop = self.importer_state.clone();
        let rescan_drop = self.needs_rescan.clone();
        let eng_bg = self.engine.clone();
        let ov_bg = self.overlay.clone();
        let rescan_bg = self.needs_rescan.clone();
        let cur_dir_create = self.current_dir.clone();
        let eng_create = self.engine.clone();
        let rescan_create = self.needs_rescan.clone();
        let can_back = !self.nav_back.is_empty();
        let can_fwd = !self.nav_forward.is_empty();
        let (tile_w, tile_h, thumb_side) = match self.thumb_size {
            0 => (94.0_f32, 130.0_f32, 66.0_f32),
            2 => (146.0_f32, 190.0_f32, 116.0_f32),
            _ => (118.0_f32, 158.0_f32, 90.0_f32),
        };

        let scene_rev = self.engine.borrow().scene_revision();
        if scene_rev != self.last_scene_rev {
            self.last_scene_rev = scene_rev;
            self.scene_thumb_wait = 24;
        }
        if self.scene_thumb_wait > 0 {
            self.scene_thumb_wait -= 1;
            if self.scene_thumb_wait == 0 {
                let scene_handles: Vec<u64> = self
                    .path_to_handle
                    .iter()
                    .filter(|(p, _)| p.to_ascii_lowercase().ends_with(".ixscene"))
                    .map(|(_, &h)| h)
                    .collect();
                let eng = self.engine.borrow();
                for h in scene_handles {
                    eng.invalidate_thumbnail(h);
                }
            }
        }

        self.pending_thumb_poll = false;
        if self.allow_thumb_poll {
            self.engine.borrow().begin_thumbnail_frame(8);
        }
        let tile_metas: Vec<(AssetEntry, Option<Arc<RenderImage>>)> = visible_entries
            .into_iter()
            .map(|e| {
                let thumb = if e.is_dir {
                    None
                } else {
                    self.get_or_poll_thumbnail(e.handle)
                };
                (e, thumb)
            })
            .collect();
        self.allow_thumb_poll = false;

        let raw_grid_w = f32::from(self.grid_bounds.borrow().size.width);
        let grid_w = if raw_grid_w > 1.0 { raw_grid_w } else { 560.0 };
        let usable_w = (grid_w - 16.0).max(tile_w);
        let cols = ((usable_w + 8.0) / (tile_w + 8.0)).floor().max(1.0) as usize;
        let items_count = tile_metas.len();
        let row_count = items_count.div_ceil(cols);

        if let Some(reveal_target) = self.pending_reveal_scroll.take() {
            let folder_target = if reveal_target.is_dir() {
                reveal_target.clone()
            } else {
                reveal_target
                    .parent()
                    .map(|p| p.to_path_buf())
                    .unwrap_or_else(|| reveal_target.clone())
            };
            let folder_id = path_hash(&folder_target);
            if let Some(f_idx) = folder_rows.iter().position(|r| r.id == folder_id) {
                self.tree_state
                    .borrow()
                    .scroll_handle
                    .scroll_to_item(f_idx, gpui::ScrollStrategy::Center);
            }
            let reveal_key = reveal_target
                .to_string_lossy()
                .replace('\\', "/")
                .to_ascii_lowercase();
            if let Some(item_idx) = tile_metas.iter().position(|(e, _)| {
                e.path
                    .to_string_lossy()
                    .replace('\\', "/")
                    .to_ascii_lowercase()
                    == reveal_key
            }) {
                let row = item_idx / cols;
                self.grid_scroll_handle
                    .scroll_to_item(row, gpui::ScrollStrategy::Center);
            }
        }

        let gb_track = self.grid_bounds.clone();
        let folder_tree_bounds_track = self.folder_tree_bounds.clone();
        self.folder_tile_bounds.borrow_mut().clear();

        // LEFT Side: Navigation Buttons and Bradcrumbs
        let navigation_buttons = div()
            .flex()
            .items_center()
            .gap_1()
            .child(
                icon_button("cb-back", Icon::ArrowLeft, false, 20.0)
                    .when(can_back, |s| {
                        s.on_click(cx.listener(|this, _, _, cx| {
                            this.go_back();
                            cx.notify();
                        }))
                    })
                    .with_tooltip("cb-back", "Back"),
            )
            .child(
                icon_button("cb-fwd", Icon::ArrowRight, false, 20.0)
                    .when(can_fwd, |s| {
                        s.on_click(cx.listener(|this, _, _, cx| {
                            this.go_forward();
                            cx.notify();
                        }))
                    })
                    .with_tooltip("cb-fwd", "Forward"),
            )
            .child(
                icon_button("cb-up", Icon::ArrowUp, false, 20.0)
                    .when(can_up, |s| {
                        s.on_click(cx.listener(|this, _, _, cx| {
                            if let Some(cur) = self_parent_dir(&this.current_dir) {
                                this.navigate_to(cur);
                                cx.notify();
                            }
                        }))
                    })
                    .with_tooltip("cb-up", "Up to Parent Folder"),
            )
            .children(crumbs.into_iter().enumerate().map(|(idx, (label, path))| {
                div()
                    .id(("cb-crumb", idx))
                    .h(px(20.0))
                    .px_1p5()
                    .rounded(px(RADIUS_SM))
                    .flex()
                    .items_center()
                    .gap_1()
                    .text_size(font_xs())
                    .text_color(c(TEXT_SECONDARY))
                    .cursor_pointer()
                    .hover(|s| s.bg(c(BTN_BG)).text_color(c(TEXT)))
                    .on_click(cx.listener(move |this, _, _, cx| {
                        this.navigate_to(path.clone());
                        cx.notify();
                    }))
                    .child(label)
                    .child(div().text_color(c(TEXT_MUTED)).child("/"))
            }));

        let active_filter_count = self.active_filters.len();
        let filters_snapshot = self.active_filters.clone();
        let view_filter = cx.entity().clone();
        // RIGHT SIDE: Content Browser Settings & Options
        let cb_options = div()
            .flex()
            .items_center()
            .gap_1()
            .child(div().w(px(140.0)).child(search_ent))
            .child(
                ui_button(
                    "cb-filter-btn",
                    if active_filter_count > 0 {
                        format!("Filter ({active_filter_count})")
                    } else {
                        "Filter".to_string()
                    },
                    if active_filter_count > 0 {
                        ButtonVariant::Primary
                    } else {
                        ButtonVariant::Ghost
                    },
                    ButtonSize::Xs,
                    Some(Icon::Filter),
                )
                .relative()
                .child(track_trigger_bounds(
                    "cb-filter",
                    self.trigger_bounds.clone(),
                ))
                .on_click(cx.listener(move |this, ev: &gpui::ClickEvent, _, cx| {
                    let mut items: Vec<MenuItem> = AssetFilterCategory::ALL
                        .iter()
                        .map(|&cat| {
                            let v = view_filter.clone();
                            let active = filters_snapshot.contains(&cat);
                            MenuItem::toggle(cat.label(), active, move |_, cx| {
                                v.update(cx, |cb, cx| {
                                    cb.toggle_filter(cat);
                                    cx.notify();
                                });
                            })
                        })
                        .collect();
                    if !filters_snapshot.is_empty() {
                        let v_rst = view_filter.clone();
                        items.push(MenuItem::Separator);
                        items.push(
                            MenuItem::action("Reset Filters", move |_, cx| {
                                v_rst.update(cx, |cb, cx| {
                                    cb.reset_filters();
                                    cx.notify();
                                });
                            })
                            .with_icon(Icon::X, None),
                        );
                    }
                    let bounds =
                        get_trigger_bounds(&this.trigger_bounds, "cb-filter", ev.position());
                    this.overlay.borrow_mut().open_anchored_menu(
                        bounds,
                        PopoverPlacement::BottomEnd,
                        items,
                    );
                    notify_overlay_views(cx);
                    cx.notify();
                }))
                .with_tooltip("cb-filter-tip", "Filter Assets by Type"),
            )
            .child(
                icon_button(
                    "cb-hidden",
                    if self.show_hidden_folders {
                        Icon::Eye
                    } else {
                        Icon::EyeOff
                    },
                    self.show_hidden_folders,
                    20.0,
                )
                .on_click(cx.listener(|this, _, _, cx| {
                    this.set_show_hidden_folders(!this.show_hidden_folders);
                    cx.notify();
                }))
                .with_tooltip(
                    "cb-hidden-tip",
                    "Show / Hide Build & IDE Folders (bin, obj, .ignite, .ixproj)",
                ),
            )
            .child(
                icon_button("cb-rec", Icon::Layers, self.recursive, 20.0)
                    .on_click(cx.listener(|this, _, _, cx| {
                        this.recursive = !this.recursive;
                        this.rescan();
                        cx.notify();
                    }))
                    .with_tooltip("cb-rec", "Show Subfolder Contents Recursively"),
            )
            .child(
                ui_button(
                    "cb-thumb-sz",
                    match self.thumb_size {
                        0 => "S",
                        2 => "L",
                        _ => "M",
                    },
                    ButtonVariant::Ghost,
                    ButtonSize::Xs,
                    Some(Icon::Grid2x2),
                )
                .on_click(cx.listener(|this, _, _, cx| {
                    this.thumb_size = (this.thumb_size + 1) % 3;
                    cx.notify();
                }))
                .with_tooltip("cb-thumb-sz", "Cycle Asset Thumbnail Size (S / M / L)"),
            )
            .when_some(cur_dir_create, |d, dir| {
                let eng_c = eng_create.clone();
                let res_c = rescan_create.clone();
                d.child(
                    ui_button(
                        "cb-create-menu",
                        "Create",
                        ButtonVariant::Secondary,
                        ButtonSize::Xs,
                        Some(Icon::Plus),
                    )
                    .relative()
                    .child(track_trigger_bounds(
                        "cb-create",
                        self.trigger_bounds.clone(),
                    ))
                    .on_click(cx.listener(move |this, ev: &gpui::ClickEvent, _, cx| {
                        let v_created = cx.entity().downgrade();
                        let on_created: Rc<dyn Fn(PathBuf, &mut App)> =
                            Rc::new(move |abs_path, cx| {
                                if let Some(v) = v_created.upgrade() {
                                    v.update(cx, |cb, cx| cb.reveal_asset_path(abs_path, cx));
                                }
                            });
                        let items = build_asset_create_menu(
                            dir.clone(),
                            eng_c.clone(),
                            this.overlay.clone(),
                            res_c.clone(),
                            Some(on_created),
                        );
                        let bounds =
                            get_trigger_bounds(&this.trigger_bounds, "cb-create", ev.position());
                        this.overlay.borrow_mut().open_anchored_menu(
                            bounds,
                            PopoverPlacement::BottomEnd,
                            items,
                        );
                        notify_overlay_views(cx);
                        cx.notify();
                    }))
                    .with_tooltip("cb-create-menu", "Create New Asset or Folder"),
                )
            })
            .child(
                ui_button(
                    "cb-import-btn",
                    "Import...",
                    ButtonVariant::Primary,
                    ButtonSize::Xs,
                    Some(Icon::FilePlus),
                )
                .on_click(cx.listener(|this, _, _, cx| {
                    if let Some(imp) = &this.importer_state {
                        crate::panels::asset_importer::prompt_and_open_importer(
                            imp.clone(),
                            this.engine.clone(),
                            this.current_dir.clone(),
                            cx,
                        );
                    }
                    cx.notify();
                }))
                .with_tooltip("cb-import-btn", "Import 3D Models, Textures, Audio, Fonts, UI, Scripts & Assets"),
            )
            .child(
                icon_button("cb-refresh", Icon::RefreshCw, false, 20.0)
                    .on_click(cx.listener(|this, _, _, cx| {
                        this.engine.borrow().clear_thumbnails();
                        this.engine.borrow().asset_manager_refresh();
                        this.rescan();
                        cx.notify();
                    }))
                    .with_tooltip("cb-refresh", "Rescan Assets & Refresh Thumbnails"),
            );

        let filter_chip_bar = (!self.active_filters.is_empty()).then(|| {
            let mut active_list: Vec<AssetFilterCategory> =
                self.active_filters.iter().copied().collect();
            active_list.sort_by_key(|c| c.label());
            div()
                .w_full()
                .px_2()
                .py_1()
                .bg(c_alpha(SURFACE, 0xCC))
                .border_b_1()
                .border_color(c(BORDER_SUBTLE))
                .flex()
                .flex_wrap()
                .items_center()
                .gap_1()
                .children(active_list.into_iter().map(|cat| {
                    let accent = cat.accent();
                    div()
                        .id(gpui::ElementId::Name(
                            format!("cb-chip-{}", cat.label()).into(),
                        ))
                        .h(px(18.0))
                        .px_1p5()
                        .rounded(px(RADIUS_SM))
                        .bg(c_alpha(accent, 0x22))
                        .border_1()
                        .border_color(c(accent))
                        .cursor_pointer()
                        .flex()
                        .items_center()
                        .gap_1()
                        .text_size(px(10.0))
                        .text_color(c(TEXT))
                        .on_click(cx.listener(move |this, _, _, cx| {
                            this.toggle_filter(cat);
                            cx.notify();
                        }))
                        .child(div().w(px(6.0)).h(px(6.0)).rounded(px(3.0)).bg(c(accent)))
                        .child(cat.label())
                        .child(lucide_icon(Icon::X, 9.0, TEXT_MUTED))
                }))
                .child(
                    ui_button(
                        "cb-chip-reset",
                        "Reset Filters",
                        ButtonVariant::Ghost,
                        ButtonSize::Xs,
                        None,
                    )
                    .on_click(cx.listener(|this, _, _, cx| {
                        this.reset_filters();
                        cx.notify();
                    })),
                )
        });

        let panel_focus = self
            .panel_focus_handle
            .get_or_insert_with(|| cx.focus_handle())
            .clone();
        let panel_focus_key = panel_focus.clone();
        let panel_focus_grid = panel_focus.clone();
        let panel_focus_tile_src = panel_focus.clone();
        let view_focus_down = cx.entity().clone();
        let view_grid_empty = cx.entity().clone();
        let view_bg_create = cx.entity().downgrade();
        let eng_del_key = self.engine.clone();
        let ov_del_key = self.overlay.clone();
        let res_del_key = self.needs_rescan.clone();
        let last_visible_paths_ref = self.last_visible_paths.clone();

        div()
            .id("cb-panel-root")
            .track_focus(&panel_focus)
            .on_mouse_down(MouseButton::Left, move |_, window, cx| {
                window.focus(&panel_focus_key, cx);
            })
            .on_key_down(move |ev: &gpui::KeyDownEvent, window, cx| {
                let key = ev.keystroke.key.as_str();
                let is_search_focused = view_focus_down
                    .read(cx)
                    .search_input
                    .as_ref()
                    .is_some_and(|inp| inp.read(cx).focus_handle.is_focused(window));
                if is_search_focused {
                    return;
                }
                if (ev.keystroke.modifiers.control || ev.keystroke.modifiers.platform)
                    && key.eq_ignore_ascii_case("a")
                {
                    let all_paths = last_visible_paths_ref.borrow().clone();
                    if !all_paths.is_empty() {
                        cx.stop_propagation();
                        view_focus_down.update(cx, |cb, cx| {
                            cb.selection.replace(all_paths.clone());
                            let primary = cb.selection.primary().cloned();
                            cb.selected_path = primary.clone();
                            *cb.asset_details_path.borrow_mut() = primary;
                            if all_paths.len() == 1 {
                                *cb.inspector_target.borrow_mut() =
                                    InspectorTarget::Asset(all_paths[0].clone());
                            }
                            notify_editor_views(EditorViewKind::Inspector, cx);
                            cx.notify();
                        });
                    }
                    return;
                }
                if key.eq_ignore_ascii_case("delete") {
                    let selected_paths = view_focus_down.read(cx).selection.selected().to_vec();
                    if selected_paths.is_empty() {
                        return;
                    }
                    cx.stop_propagation();
                    let view_clr = view_focus_down.downgrade();
                    let on_done: Rc<dyn Fn(&mut App)> = Rc::new(move |cx| {
                        if let Some(v) = view_clr.upgrade() {
                            v.update(cx, |cb, cx| {
                                cb.selection.clear();
                                cb.selected_path = None;
                                *cb.asset_details_path.borrow_mut() = None;
                                cb.rescan();
                                cx.notify();
                            });
                        }
                    });
                    ContentBrowserPanel::open_delete_assets_modal(
                        selected_paths,
                        eng_del_key.clone(),
                        ov_del_key.clone(),
                        res_del_key.clone(),
                        Some(on_done),
                        cx,
                    );
                }
            })
            .size_full()
            .flex()
            .flex_col()
            .bg(c(PANEL_BG))
            .font_family(FONT_UI)
            // TOOLBAR: Back/Forward/Up + breadcrumbs + search + filter + size/recursive + Create + Import
            .child(
                panel_header()
                    // TOOLBAR Horizontal Scroll Area
                    .child(horizontal_toolbar_scroll(
                        "content-browser-toolbar-scroll",
                        &self.toolbar_scroll_handle,
                        div()
                            .flex()
                            .items_center()
                            .justify_between()
                            .gap_2()
                            .min_w_full()
                            .flex_shrink_0()
                            .child(navigation_buttons)
                            .child(cb_options),
                    )),
            )
            .when_some(filter_chip_bar, |col, bar| col.child(bar))

            // Body: resizable folder tree + 1:1 asset grid
            .child(
                div()
                    .flex_1()
                    .min_h_0()
                    .flex()
                    .flex_row()
                    .on_mouse_move(cx.listener(|this, ev: &MouseMoveEvent, _, cx| {
                        if this.tree_resizing {
                            let cur_x = f32::from(ev.position.x);
                            let dx = cur_x - this.tree_resize_last_x;
                            this.tree_resize_last_x = cur_x;
                            this.tree_width = (this.tree_width + dx).clamp(120.0, 440.0);
                            cx.notify();
                        }
                        if let Some((path, start_pos, ico, lbl)) = this.pending_drag_tile.clone() {
                            let dx = f32::from(ev.position.x - start_pos.x);
                            let dy = f32::from(ev.position.y - start_pos.y);
                            if (dx * dx + dy * dy) > 16.0 {
                                this.pending_drag_tile = None;
                                let paths = if this.selection.contains(&path) {
                                    this.selection.selected().to_vec()
                                } else {
                                    vec![path]
                                };
                                let paths = normalize_selected_paths(paths)
                                    .into_iter()
                                    .filter(|path| path.exists())
                                    .collect::<Vec<_>>();
                                if !paths.is_empty() {
                                    let asset_path = (paths.len() == 1)
                                        .then(|| paths[0].to_string_lossy().into_owned());
                                    this.overlay.borrow_mut().drag_ghost = Some(
                                        crate::ui::overlay::DragGhostState {
                                            position: ev.position,
                                            icon: ico,
                                            label: lbl,
                                            count: paths.len(),
                                            asset_paths: paths
                                                .iter()
                                                .map(|path| path.to_string_lossy().into_owned())
                                                .collect(),
                                            asset_path,
                                        },
                                    );
                                    notify_asset_drag_targets(cx);
                                }
                            }
                        } else {
                            let ghost_updated = {
                                let mut overlay = this.overlay.borrow_mut();
                                if let Some(ghost) = overlay.drag_ghost.as_mut() {
                                    ghost.position = ev.position;
                                    true
                                } else {
                                    false
                                }
                            };
                            if ghost_updated {
                                notify_overlay_views(cx);
                            }
                        }
                    }))
                    .on_mouse_up(
                        MouseButton::Left,
                        cx.listener(|this, ev: &MouseUpEvent, _, cx| {
                            let ghost = this.overlay.borrow().drag_ghost.clone();
                            if let Some(ghost) = ghost {
                                let tree_target = {
                                    let state = this.tree_state.borrow();
                                    this.folder_tree_rows.iter().find_map(|row| {
                                        let bounds = state.row_bounds.get(&row.id)?;
                                        bounds
                                            .contains(&ev.position)
                                            .then(|| this.folder_tree_map.get(&row.id).cloned())
                                            .flatten()
                                    })
                                };
                                let target_dir = tree_target.or_else(|| {
                                    this.folder_tile_bounds
                                        .borrow()
                                        .iter()
                                        .find_map(|(path, bounds)| {
                                            bounds.contains(&ev.position).then(|| path.clone())
                                        })
                                });
                                let dragged_paths = if ghost.asset_paths.is_empty() {
                                    ghost.asset_path.into_iter().map(PathBuf::from).collect()
                                } else {
                                    ghost.asset_paths.into_iter().map(PathBuf::from).collect()
                                };
                                if let Some(target_dir) = target_dir {
                                    let sources = normalize_selected_paths(dragged_paths)
                                        .into_iter()
                                        .map(|source| {
                                            let handle = this.resolve_handle_for_path(&source);
                                            (source, handle)
                                        })
                                        .collect::<Vec<_>>();
                                    open_move_copy_menu(
                                        sources,
                                        target_dir,
                                        this.engine.clone(),
                                        this.overlay.clone(),
                                        this.needs_rescan.clone(),
                                        ev.position,
                                        cx,
                                    );
                                }
                                this.overlay.borrow_mut().drag_ghost = None;
                                notify_asset_drag_targets(cx);
                            }
                            this.tree_resizing = false;
                            this.pending_drag_tile = None;
                            cx.notify();
                        }),
                    )
                    .child(
                        div()
                            .relative()
                            .w(px(self.tree_width))
                            .flex_shrink_0()
                            .h_full()
                            .child(
                                canvas(
                                    |_, _, _| {},
                                    move |bounds, _, _, _| {
                                        *folder_tree_bounds_track.borrow_mut() = bounds;
                                    },
                                )
                                .absolute()
                                .inset_0(),
                            )
                            .child(folder_tree_el),
                    )
                    .child(
                        div()
                            .id("cb-tree-splitter")
                            .w(px(4.0))
                            .h_full()
                            .flex_shrink_0()
                            .bg(c(BORDER_SUBTLE))
                            .hover(|s| s.bg(c(BORDER_STRONG)))
                            .cursor_ew_resize()
                            .on_mouse_down(
                                MouseButton::Left,
                                cx.listener(|this, ev: &MouseDownEvent, _, cx| {
                                    cx.stop_propagation();
                                    this.tree_resizing = true;
                                    this.tree_resize_last_x = f32::from(ev.position.x);
                                    cx.notify();
                                }),
                            ),
                    )
                    // Right side ASSET TILE
                    .child(
                        div()
                            .relative()
                            .flex_1()
                            .min_w_0()
                            .h_full()
                            .child(
                                canvas(
                                    |_, _, _| {},
                                    move |bounds, _, _, _| {
                                        *gb_track.borrow_mut() = bounds;
                                    },
                                )
                                .absolute()
                                .inset_0(),
                            )
                            .child(
                                div()
                                    .id("cb-grid-container")
                                    .size_full()
                                    .on_mouse_down(MouseButton::Left, move |ev: &MouseDownEvent, window, cx| {
                                        window.focus(&panel_focus_grid, cx);
                                        if !ev.modifiers.control && !ev.modifiers.shift {
                                            view_grid_empty.update(cx, |cb, cx| {
                                                if !cb.selection.selected().is_empty()
                                                    || cb.selected_path.is_some()
                                                {
                                                    cb.selection.clear();
                                                    cb.selected_path = None;
                                                    *cb.asset_details_path.borrow_mut() = None;
                                                    if matches!(
                                                        &*cb.inspector_target.borrow(),
                                                        InspectorTarget::Asset(_)
                                                    ) {
                                                        *cb.inspector_target.borrow_mut() =
                                                            InspectorTarget::None;
                                                    }
                                                    notify_editor_views(EditorViewKind::Inspector, cx);
                                                    cx.notify();
                                                }
                                            });
                                        }
                                    })
                                    .on_drop::<gpui::ExternalPaths>(move |paths, _, cx| {
                                        let Some(dst_dir) = cur_dir_drop.clone() else {
                                            return;
                                        };
                                        let mut raw_models: Vec<PathBuf> = Vec::new();
                                        let mut other_files: Vec<PathBuf> = Vec::new();
                                        for p in paths.paths() {
                                            if p.is_file() && is_raw_3d_source_path(p) {
                                                raw_models.push(p.clone());
                                            } else if p.is_file() {
                                                other_files.push(p.clone());
                                            }
                                        }
                                        // Copy non-3D external assets (textures, audio, etc.) into the current folder.
                                        if !other_files.is_empty() {
                                            let mut copied_any = false;
                                            for src in &other_files {
                                                if let Some(parent) = src.parent() {
                                                    if move_or_copy_unregistered_file(src, parent, &dst_dir, false).is_ok() {
                                                        copied_any = true;
                                                    }
                                                }
                                            }
                                            if copied_any {
                                                eng_drop.borrow().asset_manager_refresh();
                                                *rescan_drop.borrow_mut() = true;
                                            }
                                        }
                                        // Raw 3D source models (.fbx/.gltf/.glb/.obj) are NEVER copied into Assets/.
                                        // Read directly from the external source path and emit only native Ignite binaries.
                                        if raw_models.len() == 1 {
                                            if let Some(imp) = &imp_drop {
                                                let maybe_inspect = imp.borrow_mut().enqueue_files(
                                                    vec![raw_models[0].clone()],
                                                    Some(dst_dir.clone()),
                                                    &eng_drop.borrow(),
                                                );
                                                if let Some((mesh_path, insp_gen)) = maybe_inspect {
                                                    crate::panels::asset_importer::spawn_mesh_inspection(
                                                        imp.clone(),
                                                        mesh_path,
                                                        insp_gen,
                                                        cx,
                                                    );
                                                }
                                                notify_editor_views(EditorViewKind::Workspace, cx);
                                            } else {
                                                let eng = eng_drop.borrow();
                                                let info = eng.inspect_mesh_file(&raw_models[0].to_string_lossy());
                                                let as_skel = info.get("isSkinned").and_then(|v| v.as_bool()).unwrap_or(false);
                                                let payload = serde_json::json!({
                                                    "asSkeletal": as_skel,
                                                    "trackSourceAsset": false,
                                                    "importMaterials": true,
                                                    "importTextures": true,
                                                    "generatePrefab": true,
                                                    "optimizeMesh": true,
                                                    "generateLODs": true,
                                                    "lodCount": 4,
                                                });
                                                let _ = eng.import_mesh_file_async(
                                                    &raw_models[0].to_string_lossy(),
                                                    &dst_dir.to_string_lossy(),
                                                    &payload,
                                                );
                                                eng.asset_manager_refresh();
                                                *rescan_drop.borrow_mut() = true;
                                            }
                                        } else if raw_models.len() > 1 {
                                            let eng = eng_drop.borrow();
                                            for src in &raw_models {
                                                let info = eng.inspect_mesh_file(&src.to_string_lossy());
                                                let as_skel = info.get("isSkinned").and_then(|v| v.as_bool()).unwrap_or(false);
                                                let payload = serde_json::json!({
                                                    "asSkeletal": as_skel,
                                                    "trackSourceAsset": false,
                                                    "importMaterials": true,
                                                    "importTextures": true,
                                                    "generatePrefab": true,
                                                    "optimizeMesh": true,
                                                    "generateLODs": true,
                                                    "lodCount": 4,
                                                });
                                                let _ = eng.import_mesh_file_async(
                                                    &src.to_string_lossy(),
                                                    &dst_dir.to_string_lossy(),
                                                    &payload,
                                                );
                                            }
                                            eng.asset_manager_refresh();
                                            *rescan_drop.borrow_mut() = true;
                                        }
                                        notify_editor_views(EditorViewKind::ContentBrowser, cx);
                                        notify_editor_views(EditorViewKind::AssetRegistry, cx);
                                    })
                                    .on_mouse_down(MouseButton::Right, move |ev: &MouseDownEvent, _, cx| {
                                        let Some(dir) = cur_dir_bg.clone() else {
                                            return;
                                        };
                                        let eng_r = eng_bg.clone();
                                        let res_r = rescan_bg.clone();
                                        let d_exp = dir.clone();
                                        let v_created_bg = view_bg_create.clone();
                                        let on_created_bg: Rc<dyn Fn(PathBuf, &mut App)> =
                                            Rc::new(move |abs_path, cx| {
                                                if let Some(v) = v_created_bg.upgrade() {
                                                    v.update(cx, |cb, cx| {
                                                        cb.reveal_asset_path(abs_path, cx)
                                                    });
                                                }
                                            });
                                        let mut items = build_asset_create_menu(
                                            dir.clone(),
                                            eng_bg.clone(),
                                            ov_bg.clone(),
                                            rescan_bg.clone(),
                                            Some(on_created_bg),
                                        );
                                        items.push(MenuItem::Separator);
                                        items.push(
                                            MenuItem::action("Refresh", move |_, cx| {
                                                eng_r.borrow().asset_manager_refresh();
                                                *res_r.borrow_mut() = true;
                                                notify_editor_views(EditorViewKind::ContentBrowser, cx);
                                                notify_editor_views(EditorViewKind::AssetRegistry, cx);
                                            })
                                            .with_icon(Icon::RefreshCw, None),
                                        );
                                        items.push(
                                            MenuItem::action("Open in Explorer", move |_, _| {
                                                let _ = std::process::Command::new("explorer")
                                                    .arg(&d_exp)
                                                    .spawn();
                                            })
                                            .with_icon(Icon::ExternalLink, None),
                                        );
                                        ov_bg.borrow_mut().open_context_menu(ev.position, items);
                                        notify_overlay_views(cx);
                                    })
                                    .child(if self.root_dir.is_none() {
                                        div()
                                            .size_full()
                                            .p_2()
                                            .text_size(font_xs())
                                            .text_color(c(TEXT_MUTED))
                                            .child("Open a project to browse assets.")
                                            .into_any_element()
                                    } else {
                                        let tile_metas_rc = Rc::new(tile_metas);
                                        let ordered_paths_vec: Vec<PathBuf> = tile_metas_rc
                                            .iter()
                                            .map(|(entry, _)| entry.path.clone())
                                            .collect();
                                        *self.last_visible_paths.borrow_mut() =
                                            ordered_paths_vec.clone();
                                        let ordered_paths_rc = Rc::new(ordered_paths_vec);
                                        let panel_focus_tile_grid = panel_focus_tile_src.clone();
                                        let thumb_cache_rc = Rc::new(
                                            tile_metas_rc
                                                .iter()
                                                .filter_map(|(e, t)| t.as_ref().map(|_| e.handle))
                                                .collect::<HashSet<u64>>(),
                                        );
                                        let view_grid = cx.entity().clone();
                                        let eng_grid = self.engine.clone();
                                        let tgt_grid = self.inspector_target.clone();
                                        let ov_grid = self.overlay.clone();
                                        let rescan_grid = self.needs_rescan.clone();
                                        let open_cb_grid = self.on_open_asset.clone();
                                        let open_batch_grid = self.on_open_batch_edit.clone();
                                        let sel_path_grid = selected_paths.clone();
                                        let order_paths_grid = ordered_paths_rc.clone();
                                        let folder_tile_bounds = self.folder_tile_bounds.clone();

                                        div()
                                            .relative()
                                            .size_full()
                                            .child(
                                                uniform_list("cb-grid", row_count, move |range, _, _| {
                                                    range
                                                        .map(|row_idx| {
                                                            let start = row_idx * cols;
                                                            let end = (start + cols).min(tile_metas_rc.len());
                                                            div()
                                                                .id(("cb-grid-row", row_idx))
                                                                .w_full()
                                                                .h(px(tile_h + 8.0))
                                                                .px_2()
                                                                .pt_1()
                                                                .flex()
                                                                .flex_row()
                                                                .gap_2()
                                                                .children((start..end).map(|idx| {
                                                                    let (entry, thumb_opt) = &tile_metas_rc[idx];
                                                                    let asset_handle = entry.handle;
                                                                    let has_thumb = thumb_opt.is_some()
                                                                        || thumb_cache_rc.contains(&asset_handle);
                                                                    let is_selected = sel_path_grid.contains(&entry.path);
                                                                    let path = entry.path.clone();
                                                                    let path_ctx = entry.path.clone();
                                                                    let is_dir = entry.is_dir;
                                                                    let eng_item = eng_grid.clone();
                                                                    let tgt_item = tgt_grid.clone();
                                                                    let ov_item = ov_grid.clone();
                                                                    let rescan_item = rescan_grid.clone();
                                                                    let view_item = view_grid.clone();
                                                                    let view_context = view_grid.clone();
                                                                    let view_down = view_grid.clone();
                                                                    let view_up = view_grid.clone();
                                                                    let ordered_paths = order_paths_grid.clone();
                                                                    let e_name_drag = entry.name.clone();
                                                                    let e_icon_drag = entry.icon;
                                                                    let e_path_drag = entry.path.clone();
                                                                    let open_cb_ctx = open_cb_grid.clone();
                                                                    let open_batch_ctx = open_batch_grid.clone();
                                                                    let tile_tooltip = entry.tooltip_text.clone();
                                                                    let thumb_opt = thumb_opt.clone();
                                                                    let bounds_map = folder_tile_bounds.clone();
                                                                    let bounds_path = path.clone();

                                                                    div()
                                                                        .id(("cb-tile", idx))
                                                                        .relative()
                                                                        .w(px(tile_w))
                                                                        .h(px(tile_h))
                                                                        .rounded(px(RADIUS_MD))
                                                                        .overflow_hidden()
                                                                        .flex()
                                                                        .flex_col()
                                                                        .cursor_pointer()
                                                                        .bg(c(if is_selected { PRIMARY_BG } else { SURFACE }))
                                                                        .border_1()
                                                                        .border_color(c(if is_selected {
                                                                            PRIMARY_BG
                                                                        } else {
                                                                            BORDER_SUBTLE
                                                                        }))
                                                                        .hover(|s| {
                                                                            if is_selected {
                                                                                s
                                                                            } else {
                                                                                s.bg(c(BTN_BG)).border_color(c(BORDER_STRONG))
                                                                            }
                                                                        })
                                                                        .on_mouse_down(
                                                                            // Handle mouse down on the asset tile
                                                                            MouseButton::Left,
                                                                            {
                                                                                let e_path_down = e_path_drag.clone();
                                                                                let pf_tile = panel_focus_tile_grid.clone();
                                                                                move |ev: &MouseDownEvent, window, cx| {
                                                                                    cx.stop_propagation();
                                                                                    window.focus(&pf_tile, cx);
                                                                                    view_down.update(cx, |this, cx| {
                                                                                        // Double-click: open asset
                                                                                        if ev.click_count >= 2 {
                                                                                            this.pending_drag_tile = None;
                                                                                            this.selection.set_single(Some(path.clone()));
                                                                                            this.selected_path = Some(path.clone());
                                                                                            *this.asset_details_path.borrow_mut() = Some(path.clone());
                                                                                            notify_editor_views(EditorViewKind::Inspector, cx);
                                                                                            this.overlay.borrow_mut().drag_ghost = None;
                                                                                            notify_overlay_views(cx);
                                                                                            this.selected_path = Some(path.clone());
                                                                                            if is_dir {
                                                                                                this.navigate_to(path.clone());
                                                                                            } else if path
                                                                                                .extension()
                                                                                                .is_some_and(|e| {
                                                                                                    e.eq_ignore_ascii_case("ixscene")
                                                                                                })
                                                                                            {
                                                                                                this.engine
                                                                                                    .borrow_mut()
                                                                                                    .scene_open(&path.to_string_lossy());
                                                                                                *this.inspector_target.borrow_mut() =
                                                                                                    InspectorTarget::None;
                                                                                                notify_scene_views(cx);
                                                                                            } else if crate::panels::code_editor::is_script_path(&path) {
                                                                                                if let Some(cb) = &this.on_open_script {
                                                                                                    cb(path.clone(), window, cx);
                                                                                                } else if asset_handle != 0 {
                                                                                                    if let Some(cb) = &this.on_open_asset {
                                                                                                        cb(asset_handle, window, cx);
                                                                                                    }
                                                                                                }
                                                                                            } else if asset_handle != 0 {
                                                                                                if let Some(cb) = &this.on_open_asset {
                                                                                                    cb(asset_handle, window, cx);
                                                                                                }
                                                                                            }
                                                                                        } else {
                                                                                            // Keep a plain-clicked member of an existing selection selected
                                                                                            // until mouse-up, so dragging it carries the whole batch.
                                                                                            let preserve_drag_selection = !ev.modifiers.control
                                                                                                && !ev.modifiers.shift
                                                                                                && this.selection.contains(&e_path_down);
                                                                                            if preserve_drag_selection {
                                                                                                this.selection.set_primary(&e_path_down);
                                                                                            } else {
                                                                                                this.selection.select_click(
                                                                                                    Some(e_path_down.clone()),
                                                                                                    ev.modifiers.control,
                                                                                                    ev.modifiers.shift,
                                                                                                    &ordered_paths,
                                                                                                );
                                                                                            }
                                                                                            this.selected_path = this.selection.primary().cloned();
                                                                                            this.pending_drag_tile = Some((
                                                                                                e_path_down.clone(),
                                                                                                ev.position,
                                                                                                e_icon_drag,
                                                                                                e_name_drag.clone(),
                                                                                            ));
                                                                                        }
                                                                                        cx.notify();
                                                                                    });
                                                                                }
                                                                            },
                                                                        )
                                                                        .on_mouse_up(
                                                                            MouseButton::Left,
                                                                            move |_, _, cx| {
                                                                                view_up.update(cx, |this, cx| {
                                                                                    let was_dragging = this.overlay.borrow().drag_ghost.is_some()
                                                                                        || this.pending_drag_tile.is_none();
                                                                                    this.pending_drag_tile = None;
                                                                                    if !was_dragging {
                                                                                        let primary = this.selection.primary().cloned();
                                                                                        this.selected_path = primary.clone();
                                                                                        *this.asset_details_path.borrow_mut() = primary;
                                                                                        notify_editor_views(EditorViewKind::Inspector, cx);
                                                                                        cx.notify();
                                                                                    }
                                                                                });
                                                                            },
                                                                        )
                                                                        .on_mouse_down(
                                                                            MouseButton::Right,
                                                                            move |ev: &MouseDownEvent, _, cx| {
                                                                                cx.stop_propagation();
                                                                                let context_path = path_ctx.clone();
                                                                                view_context.update(cx, |this, cx| {
                                                                                    *this.asset_details_path.borrow_mut() =
                                                                                        Some(context_path.clone());
                                                                                    if !this.selection.contains(&context_path) {
                                                                                        this.selection.set_single(Some(context_path.clone()));
                                                                                        this.selected_path = Some(context_path.clone());
                                                                                        cx.notify();
                                                                                    }
                                                                                    notify_editor_views(EditorViewKind::Inspector, cx);
                                                                                });
                                                                                let is_scene = path_ctx
                                                                                    .extension()
                                                                                    .is_some_and(|e| e.eq_ignore_ascii_case("ixscene"));
                                                                                let p_open = path_ctx.clone();
                                                                                let p_ren = path_ctx.clone();
                                                                                let p_copy = path_ctx.clone();
                                                                                let p_exp = path_ctx.clone();

                                                                                let eng_o = eng_item.clone();
                                                                                let tgt_o = tgt_item.clone();
                                                                                let v_o = view_item.clone();
                                                                                let eng_ren = eng_item.clone();
                                                                                let ov_ren = ov_item.clone();
                                                                                let res_ren = rescan_item.clone();
                                                                                let eng_del = eng_item.clone();
                                                                                let ov_del = ov_item.clone();
                                                                                let res_del = rescan_item.clone();
                                                                                let eng_dup = eng_item.clone();
                                                                                let res_dup = rescan_item.clone();
                                                                                let eng_reimp = eng_item.clone();
                                                                                let eng_def = eng_item.clone();

                                                                                let mut items = Vec::new();
                                                                                let ctx_sel_batch: Vec<PathBuf> = view_context
                                                                                    .read(cx)
                                                                                    .selection
                                                                                    .contains(&path_ctx)
                                                                                    .then(|| view_context.read(cx).selection.selected().to_vec())
                                                                                    .filter(|v| !v.is_empty())
                                                                                    .unwrap_or_else(|| vec![path_ctx.clone()]);
                                                                                if ctx_sel_batch.len() > 1 {
                                                                                    if let Some(batch_cb) = open_batch_ctx.clone() {
                                                                                        let batch_paths = ctx_sel_batch.clone();
                                                                                        items.push(
                                                                                            MenuItem::action(
                                                                                                format!("Batch Edit {} Assets...", batch_paths.len()),
                                                                                                move |win, cx| {
                                                                                                    batch_cb(batch_paths.clone(), win, cx);
                                                                                                },
                                                                                            )
                                                                                            .with_icon(Icon::SlidersHorizontal, None),
                                                                                        );
                                                                                        items.push(MenuItem::Separator);
                                                                                    }
                                                                                }
                                                                                if is_dir {
                                                                                    items.push(
                                                                                        MenuItem::action("Open Folder", move |_, cx| {
                                                                                            let p = p_open.clone();
                                                                                            v_o.update(cx, |cb, cx| {
                                                                                                cb.navigate_to(p);
                                                                                                cx.notify();
                                                                                            });
                                                                                        })
                                                                                        .with_icon(Icon::FolderOpen, None),
                                                                                    );
                                                                                } else if is_scene {
                                                                                    items.push(
                                                                                        MenuItem::action("Open Scene", move |_, cx| {
                                                                                            eng_o.borrow_mut().scene_open(
                                                                                                &p_open.to_string_lossy(),
                                                                                            );
                                                                                            *tgt_o.borrow_mut() = InspectorTarget::None;
                                                                                            notify_scene_views(cx);
                                                                                        })
                                                                                        .with_icon(Icon::Globe, None),
                                                                                    );
                                                                                    if asset_handle != 0 {
                                                                                        items.push(
                                                                                            MenuItem::action("Set as Default Scene", move |_, _| {
                                                                                                eng_def.borrow().set_default_scene(asset_handle);
                                                                                            })
                                                                                            .with_icon(Icon::Check, None),
                                                                                        );
                                                                                    }
                                                                                } else if !is_dir && asset_handle != 0 {
                                                                                    if let Some(cb) = open_cb_ctx.clone() {
                                                                                        items.push(
                                                                                            MenuItem::action("Open in Asset Editor", move |win, cx| {
                                                                                                cb(asset_handle, win, cx);
                                                                                            })
                                                                                            .with_icon(Icon::SquarePen, None),
                                                                                        );
                                                                                    }
                                                                                }
                                                                                if !is_dir && asset_handle != 0 {
                                                                                    items.push(
                                                                                        MenuItem::action("Duplicate", move |_, cx| {
                                                                                            eng_dup.borrow().duplicate_asset(asset_handle);
                                                                                            *res_dup.borrow_mut() = true;
                                                                                            notify_editor_views(EditorViewKind::ContentBrowser, cx);
                                                                                            notify_editor_views(EditorViewKind::AssetRegistry, cx);
                                                                                        })
                                                                                        .with_icon(Icon::Copy, None),
                                                                                    );
                                                                                    items.push(
                                                                                        MenuItem::action("Reimport", move |_, cx| {
                                                                                            eng_reimp.borrow().reimport_asset(asset_handle);
                                                                                            notify_editor_views(EditorViewKind::ContentBrowser, cx);
                                                                                        })
                                                                                        .with_icon(Icon::RefreshCw, None),
                                                                                    );
                                                                                }
                                                                                items.push(
                                                                                    MenuItem::action("Rename...", move |_, cx| {
                                                                                        ContentBrowserPanel::open_rename_asset_modal(
                                                                                            p_ren.clone(),
                                                                                            eng_ren.clone(),
                                                                                            ov_ren.clone(),
                                                                                            res_ren.clone(),
                                                                                            cx,
                                                                                        );
                                                                                    })
                                                                                    .with_icon(Icon::Pencil, None),
                                                                                );
                                                                                items.push(
                                                                                    MenuItem::action("Copy Path", move |_, cx| {
                                                                                        cx.write_to_clipboard(
                                                                                            ClipboardItem::new_string(
                                                                                                p_copy.to_string_lossy().into_owned(),
                                                                                            ),
                                                                                        );
                                                                                    })
                                                                                    .with_icon(Icon::Copy, None),
                                                                                );
                                                                                items.push(
                                                                                    MenuItem::action(
                                                                                        "Reveal in Explorer",
                                                                                        move |_, _| {
                                                                                            let arg = format!(
                                                                                                "/select,{}",
                                                                                                p_exp.to_string_lossy()
                                                                                            );
                                                                                            let _ =
                                                                                                std::process::Command::new("explorer")
                                                                                                    .arg(arg)
                                                                                                    .spawn();
                                                                                        },
                                                                                    )
                                                                                    .with_icon(Icon::ExternalLink, None),
                                                                                );
                                                                                let p_del = path_ctx.clone();
                                                                                let del_batch: Vec<PathBuf> = view_context
                                                                                    .read(cx)
                                                                                    .selection
                                                                                    .contains(&path_ctx)
                                                                                    .then(|| view_context.read(cx).selection.selected().to_vec())
                                                                                    .filter(|v| !v.is_empty())
                                                                                    .unwrap_or_else(|| vec![p_del.clone()]);
                                                                                let del_batch_len = del_batch.len();
                                                                                let del_label = if del_batch_len > 1 {
                                                                                    format!("Delete {del_batch_len} Items...")
                                                                                } else {
                                                                                    "Delete...".to_string()
                                                                                };
                                                                                let view_del_done = view_item.downgrade();
                                                                                items.push(MenuItem::Separator);
                                                                                items.push(
                                                                                    MenuItem::action(del_label, move |_, cx| {
                                                                                        let vd = view_del_done.clone();
                                                                                        let on_done: Rc<dyn Fn(&mut App)> = Rc::new(move |cx| {
                                                                                            if let Some(v) = vd.upgrade() {
                                                                                                v.update(cx, |cb, cx| {
                                                                                                    cb.selection.clear();
                                                                                                    cb.selected_path = None;
                                                                                                    *cb.asset_details_path.borrow_mut() = None;
                                                                                                    cb.rescan();
                                                                                                    cx.notify();
                                                                                                });
                                                                                            }
                                                                                        });
                                                                                        ContentBrowserPanel::open_delete_assets_modal(
                                                                                            del_batch.clone(),
                                                                                            eng_del.clone(),
                                                                                            ov_del.clone(),
                                                                                            res_del.clone(),
                                                                                            Some(on_done),
                                                                                            cx,
                                                                                        );
                                                                                    })
                                                                                    .with_icon(Icon::Trash2, None)
                                                                                    .destructive(),
                                                                                );
                                                                                ov_item
                                                                                    .borrow_mut()
                                                                                    .open_context_menu(ev.position, items);
                                                                                notify_overlay_views(cx);
                                                                            },
                                                                        )
                                                                        .with_tooltip(format!("cb-tile-tip-{idx}"), tile_tooltip)
                                                                        // Top: edge-to-edge UE5 thumbnail area
                                                                        .child(
                                                                            div()
                                                                                .relative()
                                                                                .w_full()
                                                                                .h(px(thumb_side))
                                                                                .flex_shrink_0()
                                                                                .bg(c_alpha(PANEL_BG, 0x99))
                                                                                .flex()
                                                                                .items_center()
                                                                                .justify_center()
                                                                                .overflow_hidden()
                                                                                .when_some(thumb_opt, |d, rimg| {
                                                                                    d.child(img(rimg).size_full().object_fit(ObjectFit::Contain))
                                                                                })
                                                                                .when(!entry.is_dir && !has_thumb, |d| {
                                                                                    d.child(lucide_icon(
                                                                                        entry.icon,
                                                                                        26.0,
                                                                                        if is_selected { PRIMARY_FG } else { entry.accent },
                                                                                    ))
                                                                                })
                                                                                .when(entry.is_dir, |d| {
                                                                                    d.child(lucide_icon(
                                                                                        entry.icon,
                                                                                        30.0,
                                                                                        if is_selected { PRIMARY_FG } else { entry.accent },
                                                                                    ))
                                                                                })
                                                                                .child(
                                                                                    div()
                                                                                        .absolute()
                                                                                        .top_1()
                                                                                        .right_1()
                                                                                        .px_1()
                                                                                        .rounded(px(RADIUS_XS))
                                                                                        .bg(c_alpha(PANEL_BG, 0xCC))
                                                                                        .text_size(px(9.0))
                                                                                        .text_color(c(TEXT))
                                                                                        .child(entry.tag),
                                                                                ),
                                                                        )
                                                                        // UE5 semantic color bar
                                                                        .child(
                                                                            div()
                                                                                .w_full()
                                                                                .h(px(3.0))
                                                                                .flex_shrink_0()
                                                                                .bg(c(entry.accent)),
                                                                        )
                                                                        // Bottom: 2-line wrapped + truncated label + type subtitle
                                                                        .child(
                                                                            div()
                                                                                .flex_1()
                                                                                .min_h_0()
                                                                                .w_full()
                                                                                .px_1p5()
                                                                                .py_1()
                                                                                .flex()
                                                                                .flex_col()
                                                                                .justify_between()
                                                                                .overflow_hidden()
                                                                                .child(
                                                                                    div()
                                                                                        .w_full()
                                                                                        .text_size(font_xs())
                                                                                        .line_height(px(13.5))
                                                                                        .line_clamp(2)
                                                                                        .text_ellipsis()
                                                                                        .text_color(c(if is_selected { PRIMARY_FG } else { TEXT }))
                                                                                        .child(entry.name.clone()),
                                                                                )
                                                                                .child(
                                                                                    div()
                                                                                        .w_full()
                                                                                        .text_size(px(9.5))
                                                                                        .text_color(c(if is_selected { PRIMARY_FG } else { TEXT_MUTED }))
                                                                                        .truncate()
                                                                                        .child(entry.type_label.clone()),
                                                                                ),
                                                                        )
                                                                        .child(
                                                                            canvas(
                                                                                move |_, _, _| {},
                                                                                move |bounds, _, _, _| {
                                                                                    if is_dir {
                                                                                        bounds_map
                                                                                            .borrow_mut()
                                                                                            .insert(bounds_path.clone(), bounds);
                                                                                    }
                                                                                },
                                                                            )
                                                                            .absolute()
                                                                            .inset_0(),
                                                                        )
                                                                }))
                                                        })
                                                        .collect()
                                                })
                                                .track_scroll(&self.grid_scroll_handle)
                                                .size_full(),
                                            )
                                            .when_some(
                                                uniform_list_scrollbar("cb-grid-scroll", &self.grid_scroll_handle),
                                                |d, bar| d.child(bar),
                                            )
                                            .into_any_element()
                                    }),
                            ),
                    ),
            )
    }

    fn breadcrumbs(&self) -> Vec<(String, PathBuf)> {
        let Some(root) = &self.root_dir else {
            return Vec::new();
        };
        let Some(cur) = &self.current_dir else {
            return Vec::new();
        };
        let root_label = self
            .engine
            .borrow()
            .project_name()
            .unwrap_or_else(|| "Project".to_string());
        let mut out = vec![(root_label, root.clone())];
        if let Ok(rel) = cur.strip_prefix(root) {
            let mut acc = root.clone();
            for comp in rel.components() {
                acc.push(comp.as_os_str());
                out.push((comp.as_os_str().to_string_lossy().into_owned(), acc.clone()));
            }
        }
        out
    }
}

fn is_hidden_build_folder(name: &str) -> bool {
    if name.starts_with('.') {
        return true;
    }
    matches!(
        name.to_ascii_lowercase().as_str(),
        "bin" | "obj" | "intermediate"
    )
}

fn is_hidden_root_file(name: &str) -> bool {
    if name.starts_with('.') {
        return true;
    }
    let lower = name.to_ascii_lowercase();
    lower.ends_with(".ixproj")
        || lower.ends_with(".slnx")
        || lower.ends_with(".csproj")
        || lower.ends_with(".ixreg")
        || lower.ends_with(".ign")
        || lower.ends_with(".user")
        || lower.ends_with(".meta")
}

fn path_hash(p: &Path) -> u64 {
    let mut hash: u64 = 0xcbf29ce484222325;
    for b in p.to_string_lossy().as_bytes() {
        hash ^= *b as u64;
        hash = hash.wrapping_mul(0x100000001b3);
    }
    if hash == 0 { 1 } else { hash }
}

fn scan_dir_recursive(
    dir: &Path,
    label: String,
    depth: usize,
    show_hidden: bool,
    collapsed: &HashSet<u64>,
    rows: &mut Vec<TreeRow>,
    map: &mut HashMap<u64, PathBuf>,
) {
    let uid = path_hash(dir);
    map.insert(uid, dir.to_path_buf());

    let mut subdirs: Vec<(String, PathBuf)> = Vec::new();
    if let Ok(rd) = std::fs::read_dir(dir) {
        for ent in rd.flatten() {
            let p = ent.path();
            if p.is_dir() {
                let name = ent.file_name().to_string_lossy().into_owned();
                if show_hidden || !is_hidden_build_folder(&name) {
                    subdirs.push((name, p));
                }
            }
        }
    }
    subdirs.sort_by(|a, b| a.0.to_ascii_lowercase().cmp(&b.0.to_ascii_lowercase()));

    let has_children = !subdirs.is_empty();
    let is_collapsed = collapsed.contains(&uid);
    let is_scripts_top = depth == 1 && label.eq_ignore_ascii_case("scripts");

    rows.push(TreeRow {
        id: uid,
        label,
        icon: if is_scripts_top {
            Icon::Code
        } else if is_collapsed || !has_children {
            Icon::Folder
        } else {
            Icon::FolderOpen
        },
        icon_color: if is_scripts_top {
            ACCENT_SCRIPT_CS
        } else {
            ACCENT_FOLDER
        },
        badge: None,
        depth,
        has_children,
        is_collapsed,
        is_dimmed: false,
        is_visible: None,
        accent_label: None,
    });

    if has_children && !is_collapsed {
        for (sub_name, sub_path) in subdirs {
            scan_dir_recursive(
                &sub_path,
                sub_name,
                depth + 1,
                show_hidden,
                collapsed,
                rows,
                map,
            );
        }
    }
}

fn asset_visuals(path: &Path, is_dir: bool) -> (&'static str, Icon, u32) {
    if is_dir {
        let dir_name = path
            .file_name()
            .and_then(|s| s.to_str())
            .unwrap_or_default();
        if dir_name.eq_ignore_ascii_case("scripts") {
            return ("SCR", Icon::Code, ACCENT_SCRIPT_CS);
        }
        return ("DIR", Icon::Folder, ACCENT_FOLDER);
    }
    let ext = path
        .extension()
        .map(|s| s.to_string_lossy().to_ascii_lowercase())
        .unwrap_or_default();
    match ext.as_str() {
        "ixscene" => ("SCN", Icon::Globe, ACCENT_PREFAB),
        "ixworld" => ("WLD", Icon::Globe, crate::ui::theme::ACCENT_ENVIRONMENT),
        "ixmat" | "ixmat2d" => ("MAT", Icon::Sparkles, ACCENT_MATERIAL),
        "skmesh" => ("SK MSH", Icon::Box, ACCENT_SKELETAL_MESH),
        "mesh" => ("S MSH", Icon::Box, ACCENT_STATIC_MESH),
        "ixskel" => ("SKEL", Icon::LayoutGrid, ACCENT_SKELETON),
        "ixprefab" => ("PFB", Icon::Package, ACCENT_PREFAB),
        "ixanim" | "ixanimctrl" | "ac" | "ac2d" | "anim2d" => ("ANM", Icon::Activity, ACCENT_ANIMATION),
        "bsp" | "ixblend" => ("BLS", Icon::SlidersHorizontal, ACCENT_ANIMATION),
        "mtg" | "ixmontage" => ("MTG", Icon::Film, ACCENT_ANIMATION),
        "ixloco" => ("LOC", Icon::Move, ACCENT_ANIMATION),
        "ixsp" => ("SPR", Icon::Grid2x2, ACCENT_WIDGET),
        "ixso" => ("SO", Icon::Package, ACCENT_SCRIPT_CS),
        "ixterrain" | "terrain" | "ter" => ("TER", Icon::Map, crate::ui::theme::ACCENT_ENVIRONMENT),
        "ixinputaction" => ("INP", Icon::SlidersHorizontal, crate::ui::theme::ACCENT_CAMERA),
        "ixinputctx" | "ixinput" => ("IMC", Icon::SlidersHorizontal, crate::ui::theme::ACCENT_CAMERA),
        "efk" | "efkefc" | "ixvfx" => ("VFX", Icon::Flame, STATUS_WARNING),
        "ixcue" => ("CUE", Icon::Volume2, ACCENT_AUDIO),
        "ixmixer" => ("MIX", Icon::SlidersHorizontal, ACCENT_AUDIO),
        "ixsurface" => ("SRF", Icon::Volume2, ACCENT_AUDIO),
        "ixwdgt" | "wdgt" => ("WGT", Icon::LayoutGrid, ACCENT_WIDGET),
        "rml" => ("RML", Icon::FileCode, ACCENT_WIDGET),
        "html" | "htm" => ("HTML", Icon::FileCode, ACCENT_WIDGET),
        "rcss" => ("RCSS", Icon::FileCode, ACCENT_MATERIAL),
        "css" => ("CSS", Icon::FileCode, ACCENT_MATERIAL),
        "lua" => ("LUA", Icon::Code, ACCENT_SCRIPT_LUA),
        "cs" => ("CS", Icon::Code, ACCENT_SCRIPT_CS),
        "fbx" | "gltf" | "glb" | "obj" => ("MDL", Icon::Box, ACCENT_SOURCE_MESH),
        "png" | "jpg" | "jpeg" | "tga" | "hdr" | "exr" | "dds" => ("TEX", Icon::Image, ACCENT_MATERIAL),
        "wav" | "ogg" | "mp3" => ("AUD", Icon::Volume2, ACCENT_AUDIO),
        _ => ("DAT", Icon::File, ACCENT_UNKNOWN_FILES),
    }
}

fn self_parent_dir(cur: &Option<PathBuf>) -> Option<PathBuf> {
    cur.as_ref()
        .and_then(|p| p.parent().map(|pp| pp.to_path_buf()))
}

fn collect_entries_in_dir(
    dir: &Path,
    recursive: bool,
    show_hidden: bool,
    is_project_root: bool,
    out: &mut Vec<AssetEntry>,
) {
    let Ok(read_dir) = std::fs::read_dir(dir) else {
        return;
    };
    for entry in read_dir.flatten() {
        let path = entry.path();
        let name = entry.file_name().to_string_lossy().into_owned();
        if name.starts_with('.') || name.to_ascii_lowercase().ends_with(".meta") {
            continue;
        }
        let is_dir = path.is_dir();
        if is_dir && !show_hidden && is_hidden_build_folder(&name) {
            continue;
        }
        if !is_dir && is_project_root && !show_hidden && is_hidden_root_file(&name) {
            continue;
        }
        if is_dir && recursive {
            collect_entries_in_dir(&path, true, show_hidden, false, out);
            continue;
        }
        let (tag, icon, accent) = asset_visuals(&path, is_dir);
        out.push(AssetEntry {
            search_key: name.to_ascii_lowercase(),
            name,
            path,
            is_dir,
            tag,
            icon,
            accent,
            handle: 0,
            size_label: String::new(),
            type_label: String::new(),
            tooltip_text: String::new(),
        });
    }
}

fn resolve_thumb_missing(handle: u64, cache: &HashMap<u64, Option<Arc<RenderImage>>>) -> bool {
    if handle == 0 {
        return true;
    }
    !matches!(cache.get(&handle), Some(Some(_)))
}

fn build_asset_create_menu(
    dir: PathBuf,
    engine: Rc<RefCell<EngineBridge>>,
    overlay: Rc<RefCell<OverlayState>>,
    needs_rescan: Rc<RefCell<bool>>,
    on_created: Option<Rc<dyn Fn(PathBuf, &mut App)>>,
) -> Vec<MenuItem> {
    let make_create = |label: &'static str, kind: &'static str, ico: Icon| {
        let d = dir.clone();
        let e = engine.clone();
        let r = needs_rescan.clone();
        let cb_opt = on_created.clone();
        MenuItem::action(label, move |_, cx| {
            let dir_str = d.to_string_lossy();
            let handle_opt = e.borrow().create_asset(kind, &dir_str, label);
            *r.borrow_mut() = true;
            if let Some(handle) = handle_opt.filter(|&h| h != 0) {
                if let Some(cb) = &cb_opt {
                    let abs_opt = {
                        let eng = e.borrow();
                        let proj = eng.project_directory().map(PathBuf::from);
                        eng.asset_registry_entries()
                            .into_iter()
                            .find(|entry| entry.handle == handle)
                            .and_then(|entry| {
                                let p = PathBuf::from(&entry.path);
                                if p.is_absolute() {
                                    Some(p)
                                } else {
                                    proj.map(|root| root.join(p))
                                }
                            })
                    };
                    if let Some(abs_path) = abs_opt {
                        cb(abs_path, cx);
                    }
                }
            }
            notify_editor_views(EditorViewKind::ContentBrowser, cx);
            notify_editor_views(EditorViewKind::AssetRegistry, cx);
        })
        .with_icon(ico, None)
    };

    let d_fld = dir.clone();
    let e_fld = engine.clone();
    let o_fld = overlay.clone();
    let r_fld = needs_rescan.clone();
    let cb_fld = on_created.clone();

    vec![
        MenuItem::action("New Folder...", move |_, cx| {
            ContentBrowserPanel::open_new_folder_modal(
                d_fld.clone(),
                e_fld.clone(),
                o_fld.clone(),
                r_fld.clone(),
                cb_fld.clone(),
                cx,
            );
        })
        .with_icon(Icon::FolderPlus, None),
        MenuItem::Separator,
        make_create("Scene", "Scene", Icon::Globe),
        make_create("Material", "Material", Icon::Sparkles),
        make_create("Material 2D", "Material2D", Icon::Image),
        MenuItem::submenu(
            "2D & UI",
            vec![
                make_create("Sprite Sheet", "SpriteSheet", Icon::Grid2x2),
                make_create("Animation 2D", "Animation2D", Icon::Film),
                make_create(
                    "Animator Controller 2D",
                    "AnimatorController2D",
                    Icon::Activity,
                ),
                make_create("Widget Canvas", "Widget", Icon::LayoutGrid),
            ],
        )
        .with_icon(Icon::LayoutGrid, None),
        MenuItem::submenu(
            "3D Animation",
            vec![
                make_create("Animator Controller", "AnimatorController", Icon::Activity),
                make_create("Blend Space", "BlendSpace", Icon::SlidersHorizontal),
                make_create("Animation Montage", "AnimationMontage", Icon::Film),
                make_create("Locomotion Controller", "LocomotionController", Icon::Move),
            ],
        )
        .with_icon(Icon::Activity, None),
        MenuItem::submenu(
            "Input",
            vec![
                make_create("Input Action", "InputAction", Icon::SlidersHorizontal),
                make_create(
                    "Input Mapping Context",
                    "InputMappingContext",
                    Icon::SlidersHorizontal,
                ),
            ],
        )
        .with_icon(Icon::SlidersHorizontal, None),
        MenuItem::submenu(
            "Audio",
            vec![
                make_create("Sound Cue", "SoundCue", Icon::Volume2),
                make_create("Audio Mixer", "AudioMixer", Icon::SlidersHorizontal),
                make_create("Surface Audio Table", "SurfaceAudioTable", Icon::Volume2),
            ],
        )
        .with_icon(Icon::Volume2, None),
        make_create("VFX Effect", "VfxEffect", Icon::Flame),
        make_create("Terrain Data", "Terrain", Icon::Map),
        MenuItem::Separator,
        make_create("Lua Script", "LuaScript", Icon::Code),
        make_create("C# Script", "CSharpScript", Icon::Code),
    ]
}

fn open_move_copy_menu(
    sources: Vec<(PathBuf, u64)>,
    target_dir: PathBuf,
    engine: Rc<RefCell<EngineBridge>>,
    overlay: Rc<RefCell<OverlayState>>,
    needs_rescan: Rc<RefCell<bool>>,
    anchor: Point<Pixels>,
    cx: &mut App,
) {
    if sources.is_empty() || !target_dir.is_dir() {
        return;
    }

    let target_label = target_dir
        .file_name()
        .map(|name| name.to_string_lossy().into_owned())
        .unwrap_or_else(|| target_dir.to_string_lossy().into_owned());
    let make_action = |move_item: bool| {
        let sources = sources.clone();
        let target_dir = target_dir.clone();
        let engine = engine.clone();
        let needs_rescan = needs_rescan.clone();
        let label = if move_item { "Move Here" } else { "Copy Here" };
        let icon = if move_item { Icon::Move } else { Icon::Copy };
        MenuItem::action(label, move |_, cx| {
            let mut changed = false;
            for (source, handle) in &sources {
                match move_or_copy_asset(&engine.borrow(), source, &target_dir, *handle, move_item)
                {
                    Ok(()) => changed = true,
                    Err(error) => {
                        log::warn!(
                            "[Content Browser] Could not {} '{}': {}",
                            if move_item { "move" } else { "copy" },
                            source.display(),
                            error
                        );
                    }
                }
            }
            if changed {
                let engine = engine.borrow();
                // Persist the updated AssetRegistry handles/paths just like the native
                // Content Browser, so references survive closing and reopening the project.
                if !engine.project_save() {
                    log::warn!(
                        "[Content Browser] Could not save the project after moving or copying assets"
                    );
                }
                engine.asset_manager_refresh();
            }
            *needs_rescan.borrow_mut() = true;
            notify_editor_views(EditorViewKind::ContentBrowser, cx);
            notify_editor_views(EditorViewKind::AssetRegistry, cx);
        })
        .with_icon(icon, None)
    };
    let items = vec![
        MenuItem::Header(format!("Drop into {target_label}")),
        make_action(true),
        make_action(false),
    ];
    overlay.borrow_mut().open_context_menu(anchor, items);
    notify_overlay_views(cx);
}

/// Normalizes dragged paths, removing duplicates and descendants of selected folders.
fn normalize_selected_paths(mut paths: Vec<PathBuf>) -> Vec<PathBuf> {
    paths.sort_by(|left, right| {
        left.components()
            .count()
            .cmp(&right.components().count())
            .then_with(|| left.cmp(right))
    });
    paths.dedup();

    let mut top_level = Vec::with_capacity(paths.len());
    for path in paths {
        if !top_level
            .iter()
            .any(|parent: &PathBuf| path.starts_with(parent))
        {
            top_level.push(path);
        }
    }
    top_level
}

fn folder_drag_sources(
    source_ids: Vec<u64>,
    folder_map: &HashMap<u64, PathBuf>,
    root_dir: Option<&Path>,
) -> Vec<(PathBuf, u64)> {
    let mut paths: Vec<PathBuf> = source_ids
        .into_iter()
        .filter_map(|id| folder_map.get(&id).cloned())
        .filter(|path| root_dir != Some(path.as_path()))
        .collect();
    paths.sort_by_key(|path| path.components().count());
    paths.dedup();
    let mut top_level = Vec::<PathBuf>::new();
    for path in paths {
        if !top_level.iter().any(|parent| path.starts_with(parent)) {
            top_level.push(path);
        }
    }
    top_level.into_iter().map(|path| (path, 0)).collect()
}

fn move_or_copy_asset(
    engine: &EngineBridge,
    source: &Path,
    target_dir: &Path,
    handle: u64,
    move_item: bool,
) -> Result<(), String> {
    if !target_dir.is_dir() {
        return Err("the drop target is not a directory".to_string());
    }
    if std::fs::symlink_metadata(source).is_ok_and(|metadata| metadata.file_type().is_symlink()) {
        return Err("symbolic links cannot be moved or copied".to_string());
    }
    if source.is_dir() {
        return move_or_copy_directory(engine, source, target_dir, move_item);
    }
    if !source.is_file() {
        return Err("the source is not a regular file or directory".to_string());
    }
    move_or_copy_file(engine, source, target_dir, handle, move_item).map(|_| ())
}

fn move_or_copy_file(
    engine: &EngineBridge,
    source: &Path,
    target_dir: &Path,
    handle: u64,
    move_item: bool,
) -> Result<Option<u64>, String> {
    let source_parent = source
        .parent()
        .ok_or_else(|| "the source has no parent directory".to_string())?;
    let same_directory = std::fs::canonicalize(source_parent)
        .ok()
        .zip(std::fs::canonicalize(target_dir).ok())
        .is_some_and(|(source, target)| source == target);
    if move_item && same_directory {
        return Err("the file is already in this directory".to_string());
    }

    if handle != 0 {
        if move_item {
            move_registered_asset(engine, source, source_parent, target_dir, handle)?;
            Ok(None)
        } else {
            copy_registered_asset(engine, source, source_parent, target_dir, handle).map(Some)
        }
    } else {
        move_or_copy_unregistered_file(source, source_parent, target_dir, move_item)?;
        Ok(None)
    }
}

fn move_or_copy_directory(
    engine: &EngineBridge,
    source: &Path,
    target_dir: &Path,
    move_item: bool,
) -> Result<(), String> {
    let source_parent = source
        .parent()
        .ok_or_else(|| "the source directory has no parent".to_string())?;
    let source_path = std::fs::canonicalize(source)
        .map_err(|error| format!("could not resolve source directory: {error}"))?;
    let target_path = std::fs::canonicalize(target_dir)
        .map_err(|error| format!("could not resolve target directory: {error}"))?;
    if target_path.starts_with(&source_path) {
        return Err("a directory cannot be dropped into itself or one of its descendants".into());
    }
    if move_item
        && std::fs::canonicalize(source_parent)
            .ok()
            .is_some_and(|parent| parent == target_path)
    {
        return Err("the directory is already in this folder".into());
    }

    let destination_root = unique_directory_destination(source, target_dir)?;
    let mut directories = Vec::new();
    let mut files = Vec::new();
    collect_directory_contents(source, source, &mut directories, &mut files)?;
    std::fs::create_dir(&destination_root)
        .map_err(|error| format!("could not create destination folder: {error}"))?;
    for relative_dir in directories {
        if let Err(error) = std::fs::create_dir_all(destination_root.join(relative_dir)) {
            let _ = std::fs::remove_dir_all(&destination_root);
            return Err(format!(
                "could not create nested destination folder: {error}"
            ));
        }
    }

    let mut completed = Vec::new();
    for source_file in files {
        let relative = source_file
            .strip_prefix(source)
            .map_err(|error| format!("could not resolve relative asset path: {error}"))?;
        let destination_file = destination_root.join(relative);
        let destination_parent = destination_file
            .parent()
            .ok_or_else(|| "the destination file has no parent folder".to_string())?;
        if let Err(error) = std::fs::create_dir_all(destination_parent) {
            rollback_directory_operation(engine, &destination_root, &completed, move_item);
            return Err(format!("could not create destination folder: {error}"));
        }
        let handle = engine
            .asset_handle_by_path(&source_file.to_string_lossy())
            .map(|(handle, _)| handle)
            .unwrap_or(0);
        match move_or_copy_file(engine, &source_file, destination_parent, handle, move_item) {
            Ok(copied_handle) => {
                completed.push((source_file, destination_file, handle, copied_handle))
            }
            Err(error) => {
                let rollback_errors =
                    rollback_directory_operation(engine, &destination_root, &completed, move_item);
                return if rollback_errors.is_empty() {
                    Err(format!("recursive operation failed: {error}"))
                } else {
                    Err(format!(
                        "recursive operation failed: {error}; rollback failed: {}",
                        rollback_errors.join("; ")
                    ))
                };
            }
        }
    }

    if move_item {
        if let Err(error) = std::fs::remove_dir_all(source) {
            log::warn!(
                "[Content Browser] Moved directory contents, but could not remove '{}': {}",
                source.display(),
                error
            );
        }
    }
    Ok(())
}

fn collect_directory_contents(
    root: &Path,
    current: &Path,
    directories: &mut Vec<PathBuf>,
    files: &mut Vec<PathBuf>,
) -> Result<(), String> {
    let entries = std::fs::read_dir(current)
        .map_err(|error| format!("could not read '{}': {error}", current.display()))?;
    for entry in entries {
        let entry = entry.map_err(|error| format!("could not read directory entry: {error}"))?;
        let path = entry.path();
        let file_type = entry
            .file_type()
            .map_err(|error| format!("could not inspect '{}': {error}", path.display()))?;
        if file_type.is_symlink() {
            return Err(format!(
                "symbolic link '{}' prevents a safe recursive operation",
                path.display()
            ));
        }
        if file_type.is_dir() {
            let relative = path
                .strip_prefix(root)
                .map_err(|error| format!("could not resolve '{}': {error}", path.display()))?;
            directories.push(relative.to_path_buf());
            collect_directory_contents(root, &path, directories, files)?;
        } else if file_type.is_file() && !is_paired_sidecar(&path) {
            files.push(path);
        }
    }
    Ok(())
}

fn is_paired_sidecar(path: &Path) -> bool {
    let Some(name) = path.file_name().and_then(|name| name.to_str()) else {
        return false;
    };
    if !name.to_ascii_lowercase().ends_with(".meta") {
        return false;
    }
    let Some(asset_name) = name.get(..name.len().saturating_sub(".meta".len())) else {
        return false;
    };
    path.with_file_name(asset_name).is_file()
}

fn unique_directory_destination(source: &Path, target_dir: &Path) -> Result<PathBuf, String> {
    let name = source
        .file_name()
        .and_then(|name| name.to_str())
        .ok_or_else(|| "the directory name is not valid UTF-8".to_string())?;
    let destination = target_dir.join(name);
    if !destination.exists() {
        return Ok(destination);
    }
    for suffix in 1.. {
        let candidate = target_dir.join(format!("{name}_Copy{suffix}"));
        if !candidate.exists() {
            return Ok(candidate);
        }
    }
    Err("could not find a unique destination directory name".to_string())
}

fn rollback_directory_operation(
    engine: &EngineBridge,
    destination_root: &Path,
    completed: &[(PathBuf, PathBuf, u64, Option<u64>)],
    move_item: bool,
) -> Vec<String> {
    let mut errors = Vec::new();
    for (source, destination, source_handle, copied_handle) in completed.iter().rev() {
        if move_item {
            let result = if *source_handle != 0 {
                match source.parent() {
                    Some(source_parent)
                        if engine.move_asset(*source_handle, &source_parent.to_string_lossy()) =>
                    {
                        Ok(())
                    }
                    Some(_) => Err("asset manager rejected rollback".to_string()),
                    None => Err("source asset has no parent folder".to_string()),
                }
            } else {
                match (destination.parent(), source.parent()) {
                    (Some(destination_parent), Some(source_parent)) => {
                        move_or_copy_unregistered_file(
                            destination,
                            destination_parent,
                            source_parent,
                            true,
                        )
                    }
                    _ => Err("source or destination asset has no parent folder".to_string()),
                }
            };
            if let Err(error) = result {
                errors.push(format!("'{}': {error}", source.display()));
            }
        } else if let Some(handle) = copied_handle {
            if !engine.delete_asset(*handle) {
                errors.push(format!(
                    "could not remove copied asset '{}'",
                    destination.display()
                ));
            }
        } else {
            if let Err(error) = std::fs::remove_file(destination) {
                if error.kind() != std::io::ErrorKind::NotFound {
                    errors.push(format!("'{}': {error}", destination.display()));
                }
            }
            let sidecar = sidecar_path(destination);
            if let Err(error) = std::fs::remove_file(&sidecar) {
                if error.kind() != std::io::ErrorKind::NotFound {
                    errors.push(format!("'{}': {error}", sidecar.display()));
                }
            }
        }
    }
    if errors.is_empty() {
        if let Err(error) = std::fs::remove_dir_all(destination_root) {
            errors.push(format!(
                "could not remove temporary destination '{}': {error}",
                destination_root.display()
            ));
        }
    }
    errors
}

fn move_registered_asset(
    engine: &EngineBridge,
    source: &Path,
    source_parent: &Path,
    target_dir: &Path,
    handle: u64,
) -> Result<(), String> {
    let filename = source
        .file_name()
        .ok_or_else(|| "the source has no file name".to_string())?;
    let destination = target_dir.join(filename);
    let renamed_stem = if asset_path_or_sidecar_exists(&destination) {
        Some(unique_asset_stem(source, source_parent, target_dir)?)
    } else {
        None
    };

    if let Some(stem) = &renamed_stem {
        if !engine.rename_asset(handle, stem) {
            return Err("the asset could not be renamed to avoid a name collision".to_string());
        }
    }

    if !engine.move_asset(handle, &target_dir.to_string_lossy()) {
        if let Some(original_stem) = source.file_stem().and_then(|stem| stem.to_str()) {
            if renamed_stem.is_some() && !engine.rename_asset(handle, original_stem) {
                return Err(
                    "move failed and the original asset name could not be restored".to_string(),
                );
            }
        }
        return Err("the asset manager rejected the move".to_string());
    }
    Ok(())
}

fn copy_registered_asset(
    engine: &EngineBridge,
    source: &Path,
    source_parent: &Path,
    target_dir: &Path,
    handle: u64,
) -> Result<u64, String> {
    let duplicate_handle = engine
        .duplicate_asset(handle)
        .ok_or_else(|| "the asset manager could not duplicate this asset".to_string())?;
    if std::fs::canonicalize(source_parent)
        .ok()
        .zip(std::fs::canonicalize(target_dir).ok())
        .is_some_and(|(source, target)| source == target)
    {
        return Ok(duplicate_handle);
    }

    let duplicate_path = engine.project_asset_abs_path(duplicate_handle);
    let Some(duplicate_path) = duplicate_path else {
        engine.delete_asset(duplicate_handle);
        return Err("the duplicated asset path could not be resolved".to_string());
    };
    let Some(filename) = duplicate_path.file_name() else {
        engine.delete_asset(duplicate_handle);
        return Err("the duplicated asset has no file name".to_string());
    };
    if asset_path_or_sidecar_exists(&target_dir.join(filename)) {
        let stem = match unique_asset_stem(source, source_parent, target_dir) {
            Ok(stem) => stem,
            Err(error) => {
                engine.delete_asset(duplicate_handle);
                return Err(error);
            }
        };
        if !engine.rename_asset(duplicate_handle, &stem) {
            engine.delete_asset(duplicate_handle);
            return Err("the copied asset could not be renamed to avoid a collision".to_string());
        }
    }
    if !engine.move_asset(duplicate_handle, &target_dir.to_string_lossy()) {
        engine.delete_asset(duplicate_handle);
        return Err("the copied asset could not be moved to the target directory".to_string());
    }
    Ok(duplicate_handle)
}

fn is_raw_3d_source_path(path: &Path) -> bool {
    path.extension()
        .and_then(|e| e.to_str())
        .is_some_and(|e| matches!(e.to_ascii_lowercase().as_str(), "fbx" | "gltf" | "glb" | "obj"))
}

fn move_or_copy_unregistered_file(
    source: &Path,
    source_parent: &Path,
    target_dir: &Path,
    move_item: bool,
) -> Result<(), String> {
    if is_raw_3d_source_path(source) {
        return Err("raw 3D source models (.fbx/.gltf/.glb/.obj) cannot be copied into Assets/; use the Asset Importer to generate native Ignite binaries".to_string());
    }
    let filename = source
        .file_name()
        .ok_or_else(|| "the source has no file name".to_string())?;
    let mut destination = target_dir.join(filename);
    if asset_path_or_sidecar_exists(&destination) {
        let stem = unique_asset_stem(source, source_parent, target_dir)?;
        let mut filename = stem;
        if let Some(extension) = source.extension() {
            filename.push('.');
            filename.push_str(&extension.to_string_lossy());
        }
        destination = target_dir.join(filename);
    }

    let source_sidecar = sidecar_path(source);
    let destination_sidecar = sidecar_path(&destination);
    if move_item {
        std::fs::rename(source, &destination)
            .map_err(|error| format!("could not move file: {error}"))?;
        if source_sidecar.exists() {
            if let Err(error) = std::fs::rename(&source_sidecar, &destination_sidecar) {
                let rollback = std::fs::rename(&destination, source);
                return Err(match rollback {
                    Ok(()) => format!("could not move metadata sidecar: {error}"),
                    Err(rollback_error) => format!(
                        "could not move metadata sidecar: {error}; file rollback failed: {rollback_error}"
                    ),
                });
            }
        }
    } else {
        copy_file_new(source, &destination)
            .map_err(|error| format!("could not copy file: {error}"))?;
        if source_sidecar.exists() {
            if let Err(error) = copy_file_new(&source_sidecar, &destination_sidecar) {
                let _ = std::fs::remove_file(&destination);
                let _ = std::fs::remove_file(&destination_sidecar);
                return Err(format!("could not copy metadata sidecar: {error}"));
            }
        }
    }
    Ok(())
}

fn unique_asset_stem(
    source: &Path,
    source_parent: &Path,
    target_dir: &Path,
) -> Result<String, String> {
    let source_stem = source
        .file_stem()
        .and_then(|stem| stem.to_str())
        .ok_or_else(|| "the source name is not valid UTF-8".to_string())?;
    let extension = source.extension().map(|ext| ext.to_string_lossy());
    for suffix in 1.. {
        let candidate = format!("{source_stem}_Copy{suffix}");
        let filename = match &extension {
            Some(extension) => format!("{candidate}.{extension}"),
            None => candidate.clone(),
        };
        if !asset_path_or_sidecar_exists(&source_parent.join(&filename))
            && !asset_path_or_sidecar_exists(&target_dir.join(&filename))
        {
            return Ok(candidate);
        }
    }
    Err("could not find a unique destination name".to_string())
}

fn sidecar_path(path: &Path) -> PathBuf {
    PathBuf::from(format!("{}.meta", path.to_string_lossy()))
}

fn copy_file_new(source: &Path, destination: &Path) -> std::io::Result<()> {
    let mut input = std::fs::File::open(source)?;
    let mut output = std::fs::OpenOptions::new()
        .write(true)
        .create_new(true)
        .open(destination)?;
    if let Err(error) = std::io::copy(&mut input, &mut output) {
        drop(output);
        let _ = std::fs::remove_file(destination);
        return Err(error);
    }
    Ok(())
}

fn asset_path_or_sidecar_exists(path: &Path) -> bool {
    path.exists() || sidecar_path(path).exists()
}

fn format_file_size(bytes: u64) -> String {
    const KB: f64 = 1024.0;
    const MB: f64 = KB * 1024.0;
    const GB: f64 = MB * 1024.0;
    let b = bytes as f64;
    if b >= GB {
        format!("{:.2} GB", b / GB)
    } else if b >= MB {
        format!("{:.2} MB", b / MB)
    } else if b >= KB {
        format!("{:.1} KB", b / KB)
    } else {
        format!("{bytes} B")
    }
}

impl Drop for ContentBrowserPanel {
    fn drop(&mut self) {
        if let Some(id) = self.entity_id {
            unregister_editor_view(EditorViewKind::ContentBrowser, id);
        }
    }
}

impl gpui::Render for ContentBrowserPanel {
    fn render(&mut self, window: &mut Window, cx: &mut Context<Self>) -> impl IntoElement {
        self.render_panel(window, cx)
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::sync::atomic::{AtomicU64, Ordering};

    static NEXT_TEMP_DIR: AtomicU64 = AtomicU64::new(0);

    #[test]
    fn unregistered_file_copy_and_move_avoid_collisions_and_preserve_sidecars() {
        let root = std::env::temp_dir().join(format!(
            "ignite_content_browser_{}_{}",
            std::process::id(),
            NEXT_TEMP_DIR.fetch_add(1, Ordering::Relaxed)
        ));
        let source_dir = root.join("source");
        let target_dir = root.join("target");
        std::fs::create_dir_all(&source_dir).unwrap();
        std::fs::create_dir_all(&target_dir).unwrap();

        let source_copy = source_dir.join("copy.txt");
        std::fs::write(&source_copy, "copy data").unwrap();
        std::fs::write(sidecar_path(&source_copy), "copy metadata").unwrap();
        std::fs::write(target_dir.join("copy.txt"), "existing").unwrap();
        move_or_copy_unregistered_file(&source_copy, &source_dir, &target_dir, false).unwrap();

        let copied = target_dir.join("copy_Copy1.txt");
        assert_eq!(std::fs::read_to_string(&copied).unwrap(), "copy data");
        assert_eq!(
            std::fs::read_to_string(sidecar_path(&copied)).unwrap(),
            "copy metadata"
        );
        assert!(source_copy.exists());

        let source_move = source_dir.join("move.txt");
        std::fs::write(&source_move, "move data").unwrap();
        std::fs::write(sidecar_path(&source_move), "move metadata").unwrap();
        std::fs::write(target_dir.join("move.txt"), "existing").unwrap();
        move_or_copy_unregistered_file(&source_move, &source_dir, &target_dir, true).unwrap();

        let moved = target_dir.join("move_Copy1.txt");
        assert_eq!(std::fs::read_to_string(&moved).unwrap(), "move data");
        assert_eq!(
            std::fs::read_to_string(sidecar_path(&moved)).unwrap(),
            "move metadata"
        );
        assert!(!source_move.exists());
        assert!(!sidecar_path(&source_move).exists());

        std::fs::remove_dir_all(root).unwrap();
    }

    #[test]
    fn multi_drag_normalization_deduplicates_and_excludes_descendants() {
        let root = PathBuf::from("Assets/Models");
        let nested = root.join("Nested");
        let nested_asset = nested.join("mesh.glb");
        let separate = PathBuf::from("Assets/Textures/albedo.png");

        let selected = normalize_selected_paths(vec![
            nested_asset,
            separate.clone(),
            root.clone(),
            root.clone(),
            nested,
        ]);

        assert_eq!(selected, vec![root, separate]);
    }

    #[test]
    fn folder_drag_normalization_ignores_root_and_selected_descendants() {
        let root = PathBuf::from("Assets");
        let folder = root.join("Models");
        let nested = folder.join("Nested");
        let mut folders = HashMap::new();
        folders.insert(1, root.clone());
        folders.insert(2, folder.clone());
        folders.insert(3, nested);
        folders.insert(4, root.join("Textures"));

        let sources = folder_drag_sources(vec![1, 2, 3, 4, 2], &folders, Some(&root));
        assert_eq!(sources, vec![(folder, 0), (root.join("Textures"), 0)]);
    }

    #[test]
    fn recursive_folder_scan_keeps_empty_directories_and_skips_paired_sidecars() {
        let root = std::env::temp_dir().join(format!(
            "ignite_content_browser_{}_{}",
            std::process::id(),
            NEXT_TEMP_DIR.fetch_add(1, Ordering::Relaxed)
        ));
        let source = root.join("Folder");
        let nested = source.join("Nested");
        let empty = nested.join("Empty");
        std::fs::create_dir_all(&empty).unwrap();
        let top_asset = source.join("top.asset");
        let nested_file = nested.join("nested.txt");
        std::fs::write(&top_asset, "asset").unwrap();
        std::fs::write(sidecar_path(&top_asset), "metadata").unwrap();
        std::fs::write(&nested_file, "nested").unwrap();

        let target = root.join("target");
        std::fs::create_dir_all(target.join("Folder")).unwrap();
        let destination = unique_directory_destination(&source, &target).unwrap();
        assert_eq!(destination.file_name().unwrap(), "Folder_Copy1");

        let mut directories = Vec::new();
        let mut files = Vec::new();
        collect_directory_contents(&source, &source, &mut directories, &mut files).unwrap();
        assert!(directories.contains(&PathBuf::from("Nested")));
        assert!(directories.contains(&PathBuf::from("Nested/Empty")));
        assert!(files.contains(&top_asset));
        assert!(files.contains(&nested_file));
        assert_eq!(files.len(), 2);

        std::fs::remove_dir_all(root).unwrap();
    }

    #[test]
    fn normalize_selected_paths_deduplicates_and_drops_descendants() {
        let paths = vec![
            PathBuf::from("Assets/Dungeon"),
            PathBuf::from("Assets/Dungeon/Barbarian.skmesh"),
            PathBuf::from("Assets/Dungeon/Animations/Idle_A.ixanim"),
            PathBuf::from("Assets/Dungeon"),
            PathBuf::from("Assets/Materials/foo.ixmat"),
        ];
        let normalized = normalize_selected_paths(paths);
        assert_eq!(
            normalized,
            vec![
                PathBuf::from("Assets/Dungeon"),
                PathBuf::from("Assets/Materials/foo.ixmat"),
            ]
        );
    }

    #[test]
    fn selection_select_all_includes_directories_and_clear_empties() {
        let mut sel = SelectionState::<PathBuf>::default();
        let all = vec![
            PathBuf::from("Assets/FolderA"),
            PathBuf::from("Assets/FolderB"),
            PathBuf::from("Assets/a.ixmat"),
            PathBuf::from("Assets/b.mesh"),
        ];
        sel.replace(all.clone());
        assert_eq!(sel.selected().len(), 4);
        assert!(sel.contains(&PathBuf::from("Assets/FolderA")));
        assert!(sel.contains(&PathBuf::from("Assets/b.mesh")));

        sel.clear();
        assert!(sel.selected().is_empty());
        assert_eq!(sel.primary(), None);
    }
}
