#![allow(dead_code)]

//! Project asset browser, including folder navigation and asset actions.

use std::cell::RefCell;
use std::collections::{HashMap, HashSet};
use std::path::{Path, PathBuf};
use std::rc::Rc;

use std::sync::Arc;

use gpui::{
    App, Bounds, ClipboardItem, Context, Entity, EntityId, FocusHandle, IntoElement, MouseButton,
    MouseDownEvent, MouseMoveEvent, ObjectFit, ParentElement, Pixels, Point, RenderImage, Styled,
    UniformListScrollHandle, Window, canvas, div, img, prelude::*, px, uniform_list,
};

use crate::engine::EngineBridge;
use crate::panels::asset_importer::AssetImporterState;
use crate::panels::inspector::InspectorTarget;
use crate::ui::context_menu::MenuItem;
use crate::ui::controls::{ButtonSize, ButtonVariant, icon_button, ui_button};
use crate::ui::icons::{Icon, lucide_icon};
use crate::ui::modal::ModalState;
use crate::ui::overlay::{
    EditorViewKind, OverlayState, notify_editor_views, notify_overlay_views, notify_scene_views,
    register_editor_view, unregister_editor_view,
};
use crate::ui::popover::{
    PopoverPlacement, TriggerBoundsMap, get_trigger_bounds, new_trigger_bounds_map,
    track_trigger_bounds,
};
use crate::ui::scrollbar::uniform_list_scrollbar;
use crate::ui::text_input::TextInput;
use crate::ui::theme::{
    ACCENT_ANIMATION, ACCENT_AUDIO, ACCENT_FOLDER, ACCENT_MATERIAL, ACCENT_SOURCE_MESH, ACCENT_STATIC_MESH, ACCENT_SKELETAL_MESH, ACCENT_SKELETON, ACCENT_PREFAB,
    ACCENT_SCRIPT_CS, ACCENT_SCRIPT_LUA, ACCENT_WIDGET, ACCENT_UNKONW_FILES, BORDER_STRONG, BORDER_SUBTLE,
    BTN_BG, FONT_UI, HEADER_BG, PANEL_BG, PRIMARY_BG, PRIMARY_FG, RADIUS_FULL, RADIUS_MD, RADIUS_SM,
    RADIUS_XS, SURFACE, TEXT, TEXT_MUTED, TEXT_SECONDARY, c, c_alpha, font_xs,
};
use crate::ui::tooltip::TooltipExt;
use crate::ui::tree_view::{TreeCallbacks, TreeRow, TreeState, render_tree_view};

#[derive(Clone, Debug)]
struct AssetEntry {
    name: String,
    path: PathBuf,
    is_dir: bool,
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
    overlay: Rc<RefCell<OverlayState>>,
    importer_state: Option<Rc<RefCell<AssetImporterState>>>,
    root_dir: Option<PathBuf>,
    current_dir: Option<PathBuf>,
    nav_back: Vec<PathBuf>,
    nav_forward: Vec<PathBuf>,
    selected_path: Option<PathBuf>,
    entries: Vec<AssetEntry>,
    path_to_handle: HashMap<String, u64>,
    thumb_cache: HashMap<u64, Option<Arc<RenderImage>>>,
    recursive: bool,
    thumb_size: u8,
    tree_state: Rc<RefCell<TreeState>>,
    folder_tree_rows: Vec<TreeRow>,
    folder_tree_map: HashMap<u64, PathBuf>,
    folder_tree_dirty: bool,
    grid_scroll_handle: UniformListScrollHandle,
    grid_bounds: Rc<RefCell<Bounds<Pixels>>>,
    tree_width: f32,
    tree_resizing: bool,
    tree_resize_last_x: f32,
    pending_drag_tile: Option<(PathBuf, Point<Pixels>, Icon, String)>,
    pending_reveal_scroll: Option<PathBuf>,
    trigger_bounds: TriggerBoundsMap,
    search_input: Option<Entity<TextInput>>,
    needs_rescan: Rc<RefCell<bool>>,
    on_open_asset: Option<Rc<dyn Fn(u64, &mut Window, &mut App)>>,
    last_scene_rev: u64,
    scene_thumb_wait: u8,
    pending_thumb_poll: bool,
    allow_thumb_poll: bool,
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
            overlay: Rc::new(RefCell::new(OverlayState::default())),
            importer_state: None,
            root_dir: None,
            current_dir: None,
            nav_back: Vec::new(),
            nav_forward: Vec::new(),
            selected_path: None,
            entries: Vec::new(),
            path_to_handle: HashMap::new(),
            thumb_cache: HashMap::new(),
            recursive: false,
            thumb_size: 1,
            tree_state: Rc::new(RefCell::new(TreeState::default())),
            folder_tree_rows: Vec::new(),
            folder_tree_map: HashMap::new(),
            folder_tree_dirty: true,
            grid_scroll_handle: UniformListScrollHandle::new(),
            grid_bounds: Rc::new(RefCell::new(Bounds::default())),
            tree_width: 192.0,
            tree_resizing: false,
            tree_resize_last_x: 0.0,
            pending_drag_tile: None,
            pending_reveal_scroll: None,
            trigger_bounds: new_trigger_bounds_map(),
            search_input: None,
            needs_rescan: Rc::new(RefCell::new(false)),
            on_open_asset: None,
            last_scene_rev: 0,
            scene_thumb_wait: 0,
            pending_thumb_poll: false,
            allow_thumb_poll: true,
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

    /// Sets the callback used to open a selected asset.
    pub fn set_on_open_asset(&mut self, cb: Rc<dyn Fn(u64, &mut Window, &mut App)>) {
        self.on_open_asset = Some(cb);
    }

    /// Connects the shared asset importer state to this browser.
    pub fn set_importer(&mut self, importer: Rc<RefCell<AssetImporterState>>) {
        self.importer_state = Some(importer);
    }

    /// Navigates to the directory containing an absolute asset path and reveals it.
    pub fn reveal_asset_path(&mut self, abs_path: PathBuf, cx: &mut Context<Self>) {
        if let Some(inp) = self.search_input.clone() {
            inp.update(cx, |ti, _| ti.set_value(""));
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
        self.selected_path = Some(abs_path.clone());
        self.pending_reveal_scroll = Some(abs_path);
        self.folder_tree_dirty = true;
        self.rescan();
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
        self.rescan();
    }

    /// Navigates to the preceding directory in the browser history.
    pub fn go_back(&mut self) {
        if let Some(prev) = self.nav_back.pop() {
            if let Some(cur) = self.current_dir.take() {
                self.nav_forward.push(cur);
            }
            self.current_dir = Some(prev);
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
            self.rescan();
        }
    }

    /// Returns focus targets exposed by this panel.
    pub fn focus_handles(&self, cx: &App) -> Vec<FocusHandle> {
        self.search_input
            .as_ref()
            .map(|e| vec![e.read(cx).focus_handle.clone()])
            .unwrap_or_default()
    }

    fn ensure_search(&mut self, cx: &mut Context<Self>) -> Entity<TextInput> {
        if let Some(ent) = &self.search_input {
            return ent.clone();
        }
        let ent = cx.new(|cx| {
            TextInput::new("Search assets...", cx)
                .with_leading_icon(Icon::Search)
                .with_clearable(true)
                .with_compact(true)
        });
        self.search_input = Some(ent.clone());
        ent
    }

    /// Reconciles the browser root with the currently open project.
    pub fn sync_project_root(&mut self) {
        let next_root = {
            let eng = self.engine.borrow();
            eng.project_asset_directory()
                .or_else(|| eng.project_directory())
                .map(PathBuf::from)
        };
        if next_root != self.root_dir {
            self.root_dir = next_root.clone();
            self.current_dir = next_root;
            self.selected_path = None;
            self.folder_tree_dirty = true;
            self.rescan();
        }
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
            self.path_to_handle.insert(item.norm_path.clone(), item.handle);
            handle_to_type.insert(item.handle, item.asset_type.clone());
        }
        let Some(dir) = self.current_dir.clone() else {
            return;
        };
        let mut items: Vec<AssetEntry> = Vec::new();
        collect_entries_in_dir(&dir, self.recursive, &mut items);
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
            b.is_dir
                .cmp(&a.is_dir)
                .then_with(|| a.name.to_ascii_lowercase().cmp(&b.name.to_ascii_lowercase()))
        });
        self.entries = items;
    }

    fn resolve_handle_for_path(&self, path: &Path) -> u64 {
        let norm = path.to_string_lossy().replace('\\', "/").to_ascii_lowercase();
        if let Some(root) = &self.root_dir {
            if let Some(assets_parent) = root.parent() {
                if let Ok(rel) = path.strip_prefix(assets_parent) {
                    let rel_norm = rel.to_string_lossy().replace('\\', "/").to_ascii_lowercase();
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

    fn get_or_poll_thumbnail(
        &mut self,
        handle: u64,
        probes_left: &mut usize,
    ) -> Option<Arc<RenderImage>> {
        if handle == 0 {
            return None;
        }
        if let Some(cached) = self.thumb_cache.get(&handle) {
            return cached.clone();
        }
        if !self.allow_thumb_poll || *probes_left == 0 {
            self.pending_thumb_poll = true;
            return None;
        }
        *probes_left -= 1;
        match self.engine.borrow().get_thumbnail_rgba(handle) {
            Ok(Some((w, h, rgba))) => {
                if let Some(ri) = crate::ui::rgba_to_gpui_render_image(w, h, rgba) {
                    self.thumb_cache.insert(handle, Some(ri.clone()));
                    Some(ri)
                } else {
                    self.thumb_cache.insert(handle, None);
                    None
                }
            }
            Ok(None) => {
                self.pending_thumb_poll = true;
                None // still pending in ThumbnailGenerator / AssetWorker
            }
            Err(()) => {
                self.thumb_cache.insert(handle, None);
                None
            }
        }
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
        let collapsed = &self.tree_state.borrow().collapsed;
        scan_dir_recursive(root, "Assets".to_string(), 0, collapsed, &mut rows, &mut map);
        (rows, map)
    }

    /// Opens a prompt for creating a folder in the current directory.
    pub fn open_new_folder_modal(
        parent_dir: PathBuf,
        engine: Rc<RefCell<EngineBridge>>,
        overlay: Rc<RefCell<OverlayState>>,
        needs_rescan: Rc<RefCell<bool>>,
        window: &mut Window,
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
                        notify_editor_views(EditorViewKind::ContentBrowser, cx);
                        notify_editor_views(EditorViewKind::AssetRegistry, cx);
                    }
                }
                notify_overlay_views(cx);
            },
            window,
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
        window: &mut Window,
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
                        if std::fs::rename(&path, &dst).is_ok() {
                            engine.borrow().asset_manager_refresh();
                            *needs_rescan.borrow_mut() = true;
                            notify_editor_views(EditorViewKind::ContentBrowser, cx);
                            notify_editor_views(EditorViewKind::AssetRegistry, cx);
                        }
                    }
                }
                notify_overlay_views(cx);
            },
            window,
            cx,
        );
        overlay.borrow_mut().open_modal(modal);
        notify_overlay_views(cx);
    }

    /// Opens a confirmation prompt before deleting the selected item.
    pub fn open_delete_asset_modal(
        path: PathBuf,
        is_dir: bool,
        engine: Rc<RefCell<EngineBridge>>,
        overlay: Rc<RefCell<OverlayState>>,
        needs_rescan: Rc<RefCell<bool>>,
        cx: &mut App,
    ) {
        let name = path
            .file_name()
            .map(|s| s.to_string_lossy().into_owned())
            .unwrap_or_default();
        let modal = ModalState::confirm(
            "Delete Asset",
            format!("Permanently delete '{name}' from disk?"),
            "Delete",
            true,
            move |_, cx| {
                let ok = if is_dir {
                    std::fs::remove_dir_all(&path).is_ok()
                } else {
                    std::fs::remove_file(&path).is_ok()
                };
                if ok {
                    engine.borrow().asset_manager_refresh();
                    *needs_rescan.borrow_mut() = true;
                    notify_editor_views(EditorViewKind::ContentBrowser, cx);
                    notify_editor_views(EditorViewKind::AssetRegistry, cx);
                }
                notify_overlay_views(cx);
            },
        );
        overlay.borrow_mut().open_modal(modal);
        notify_overlay_views(cx);
    }

    /// Renders the directory listing, navigation controls, and asset actions.
    pub fn render_panel(&mut self, window: &mut Window, cx: &mut Context<Self>) -> impl IntoElement {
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
        let search_query = search_ent.read(cx).value.trim().to_ascii_lowercase();
        let search_el = search_ent.update(cx, |ti, cx| ti.render_input(window, cx));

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
            .filter(|e| {
                search_query.is_empty() || e.name.to_ascii_lowercase().contains(&search_query)
            })
            .cloned()
            .collect();

        let selected_path = self.selected_path.clone();
        let view_entity = cx.entity().clone();
        let view_toggle = view_entity.clone();
        let view_collapse = view_entity.clone();
        let view_ctx = view_entity.clone();
        let fmap_select = folder_map.clone();
        let fmap_ctx = folder_map.clone();
        let ov_tree = self.overlay.clone();
        let eng_tree = self.engine.clone();
        let rescan_tree = self.needs_rescan.clone();
        let st_tree_collapse = self.tree_state.clone();
        let current_dir_opt = self.current_dir.clone();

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
                    MenuItem::action("New Folder...", move |win, cx| {
                        ContentBrowserPanel::open_new_folder_modal(
                            d_new.clone(),
                            eng_n.clone(),
                            ov_n.clone(),
                            res_n.clone(),
                            win,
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
            on_drop: None,
            on_drop_root: None,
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
        let eng_bg = self.engine.clone();
        let ov_bg = self.overlay.clone();
        let rescan_bg = self.needs_rescan.clone();
        let cur_dir_create = self.current_dir.clone();
        let eng_create = self.engine.clone();
        let rescan_create = self.needs_rescan.clone();
        let can_back = !self.nav_back.is_empty();
        let can_fwd = !self.nav_forward.is_empty();
        let (tile_w, tile_h, thumb_side) = match self.thumb_size {
            0 => (86.0_f32, 102.0_f32, 74.0_f32),
            2 => (140.0_f32, 162.0_f32, 128.0_f32),
            _ => (112.0_f32, 132.0_f32, 100.0_f32),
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
                for h in scene_handles {
                    self.thumb_cache.remove(&h);
                }
            }
        }

        self.pending_thumb_poll = false;
        let mut probes_left = 6usize;
        let tile_metas: Vec<(AssetEntry, Option<Arc<RenderImage>>)> = visible_entries
            .into_iter()
            .map(|e| {
                let thumb = if e.is_dir {
                    None
                } else {
                    self.get_or_poll_thumbnail(e.handle, &mut probes_left)
                };
                (e, thumb)
            })
            .collect();
        self.allow_thumb_poll = false;

        let raw_grid_w = f32::from(self.grid_bounds.borrow().size.width);
        let grid_w = if raw_grid_w > 1.0 {
            raw_grid_w
        } else {
            560.0
        };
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
            if let Some(item_idx) = tile_metas.iter().position(|(e, _)| e.path == reveal_target) {
                let row = item_idx / cols;
                self.grid_scroll_handle
                    .scroll_to_item(row, gpui::ScrollStrategy::Center);
            }
        }

        let gb_track = self.grid_bounds.clone();

        div()
            .size_full()
            .flex()
            .flex_col()
            .bg(c(PANEL_BG))
            .font_family(FONT_UI)
            // Toolbar: Back/Forward/Up + breadcrumbs + search + size/recursive + Create + Import
            .child(
                div()
                    .h(px(30.0))
                    .px_2()
                    .flex()
                    .items_center()
                    .justify_between()
                    .gap_2()
                    .bg(c(HEADER_BG))
                    .border_b_1()
                    .border_color(c(BORDER_SUBTLE))
                    .child(
                        div()
                            .flex()
                            .items_center()
                            .gap_1()
                            .min_w_0()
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
                            })),
                    )
                    .child(
                        div()
                            .flex()
                            .items_center()
                            .gap_1()
                            .child(div().w(px(140.0)).child(search_el))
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
                            .child(
                                div()
                                    .text_size(font_xs())
                                    .text_color(c(TEXT_MUTED))
                                    .child(format!("{items_count}")),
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
                                    .child(track_trigger_bounds("cb-create", self.trigger_bounds.clone()))
                                    .on_click(cx.listener(move |this, ev: &gpui::ClickEvent, _, cx| {
                                        let items = build_asset_create_menu(
                                            dir.clone(),
                                            eng_c.clone(),
                                            this.overlay.clone(),
                                            res_c.clone(),
                                        );
                                        let bounds = get_trigger_bounds(
                                            &this.trigger_bounds,
                                            "cb-create",
                                            ev.position(),
                                        );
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
                                        imp.borrow_mut().open(this.current_dir.clone(), &this.engine.borrow());
                                    }
                                    cx.notify();
                                }))
                                .with_tooltip("cb-import-btn", "Import 3D Model, Texture, Audio or Script"),
                            )
                            .child(
                                icon_button("cb-refresh", Icon::RefreshCw, false, 20.0)
                                    .on_click(cx.listener(|this, _, _, cx| {
                                        this.thumb_cache.clear();
                                        this.engine.borrow().asset_manager_refresh();
                                        this.rescan();
                                        cx.notify();
                                    }))
                                    .with_tooltip("cb-refresh", "Rescan Assets & Refresh Thumbnails"),
                            ),
                    ),
            )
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
                                if !path.is_dir() {
                                    this.overlay.borrow_mut().drag_ghost = Some(
                                        crate::ui::overlay::DragGhostState {
                                            position: ev.position,
                                            icon: ico,
                                            label: lbl,
                                            count: 1,
                                            asset_path: Some(path.to_string_lossy().into_owned()),
                                        },
                                    );
                                    notify_overlay_views(cx);
                                }
                            }
                        }
                    }))
                    .on_mouse_up(
                        MouseButton::Left,
                        cx.listener(|this, _, _, cx| {
                            this.tree_resizing = false;
                            this.pending_drag_tile = None;
                            cx.notify();
                        }),
                    )
                    .child(
                        div()
                            .w(px(self.tree_width))
                            .flex_shrink_0()
                            .h_full()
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
                                    .on_mouse_down(MouseButton::Right, move |ev: &MouseDownEvent, _, cx| {
                                        let Some(dir) = cur_dir_bg.clone() else {
                                            return;
                                        };
                                        let eng_r = eng_bg.clone();
                                        let res_r = rescan_bg.clone();
                                        let d_exp = dir.clone();
                                        let mut items = build_asset_create_menu(
                                            dir.clone(),
                                            eng_bg.clone(),
                                            ov_bg.clone(),
                                            rescan_bg.clone(),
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
                                        let sel_path_grid = selected_path.clone();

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
                                                                    let is_selected = sel_path_grid.as_ref() == Some(&entry.path);
                                                                    let path = entry.path.clone();
                                                                    let path_ctx = entry.path.clone();
                                                                    let is_dir = entry.is_dir;
                                                                    let eng_item = eng_grid.clone();
                                                                    let tgt_item = tgt_grid.clone();
                                                                    let ov_item = ov_grid.clone();
                                                                    let rescan_item = rescan_grid.clone();
                                                                    let view_item = view_grid.clone();
                                                                    let view_down = view_grid.clone();
                                                                    let view_up = view_grid.clone();
                                                                    let e_name_drag = entry.name.clone();
                                                                    let e_icon_drag = entry.icon;
                                                                    let e_path_drag = entry.path.clone();
                                                                    let open_cb_ctx = open_cb_grid.clone();
                                                                    let tile_tooltip = entry.tooltip_text.clone();
                                                                    let thumb_opt = thumb_opt.clone();

                                                                    div()
                                                                        .id(("cb-tile", idx))
                                                                        .relative()
                                                                        .w(px(tile_w))
                                                                        .h(px(tile_h))
                                                                        .p_1p5()
                                                                        .rounded(px(RADIUS_MD))
                                                                        .overflow_hidden()
                                                                        .flex()
                                                                        .flex_col()
                                                                        .justify_between()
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
                                                                            MouseButton::Left,
                                                                            {
                                                                                let e_path_down = e_path_drag.clone();
                                                                                move |ev: &MouseDownEvent, window, cx| {
                                                                                    view_down.update(cx, |this, cx| {
                                                                                        if ev.click_count >= 2 {
                                                                                            this.pending_drag_tile = None;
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
                                                                                            } else if asset_handle != 0 {
                                                                                                if let Some(cb) = &this.on_open_asset {
                                                                                                    cb(asset_handle, window, cx);
                                                                                                }
                                                                                            }
                                                                                        } else {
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
                                                                                        this.selected_path = Some(e_path_drag.clone());
                                                                                        *this.inspector_target.borrow_mut() =
                                                                                            InspectorTarget::Asset(e_path_drag.clone());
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
                                                                                let is_scene = path_ctx
                                                                                    .extension()
                                                                                    .is_some_and(|e| e.eq_ignore_ascii_case("ixscene"));
                                                                                let p_open = path_ctx.clone();
                                                                                let p_ren = path_ctx.clone();
                                                                                let p_del = path_ctx.clone();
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
                                                                                    MenuItem::action("Rename...", move |win, cx| {
                                                                                        ContentBrowserPanel::open_rename_asset_modal(
                                                                                            p_ren.clone(),
                                                                                            eng_ren.clone(),
                                                                                            ov_ren.clone(),
                                                                                            res_ren.clone(),
                                                                                            win,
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
                                                                                items.push(MenuItem::Separator);
                                                                                items.push(
                                                                                    MenuItem::action("Delete...", move |_, cx| {
                                                                                        ContentBrowserPanel::open_delete_asset_modal(
                                                                                            p_del.clone(),
                                                                                            is_dir,
                                                                                            eng_del.clone(),
                                                                                            ov_del.clone(),
                                                                                            res_del.clone(),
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
                                                                        .child(
                                                                            div()
                                                                                .relative()
                                                                                .w(px(thumb_side))
                                                                                .h(px(thumb_side))
                                                                                .rounded(px(RADIUS_SM))
                                                                                .bg(c_alpha(PANEL_BG, 0x88))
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
                                                                                        22.0,
                                                                                        if is_selected { PRIMARY_FG } else { entry.accent },
                                                                                    ))
                                                                                })
                                                                                .when(entry.is_dir, |d| {
                                                                                    d.child(lucide_icon(
                                                                                        entry.icon,
                                                                                        22.0,
                                                                                        if is_selected { PRIMARY_FG } else { entry.accent },
                                                                                    ))
                                                                                })
                                                                                .child(
                                                                                    div()
                                                                                        .absolute()
                                                                                        .top_0p5()
                                                                                        .right_0p5()
                                                                                        .px_1()
                                                                                        .rounded(px(RADIUS_XS))
                                                                                        .bg(c_alpha(PANEL_BG, 0xCC))
                                                                                        .text_size(font_xs())
                                                                                        .text_color(c(if is_selected {
                                                                                            PRIMARY_FG
                                                                                        } else {
                                                                                            entry.accent
                                                                                        }))
                                                                                        .child(entry.tag),
                                                                                ),
                                                                        )
                                                                        .child(
                                                                            div()
                                                                                .text_size(font_xs())
                                                                                .text_color(c(if is_selected {
                                                                                    PRIMARY_FG
                                                                                } else {
                                                                                    TEXT_SECONDARY
                                                                                }))
                                                                                .truncate()
                                                                                .child(entry.name.clone()),
                                                                        )
                                                                        // Colored bottom accent stripe
                                                                        .child(
                                                                            div()
                                                                                .absolute()
                                                                                .bottom(px(2.0))
                                                                                .left(px(RADIUS_MD))
                                                                                .right(px(RADIUS_MD))
                                                                                .h(px(2.5))
                                                                                .rounded(px(RADIUS_FULL))
                                                                                .bg(c(entry.accent)),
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
        let mut out = vec![("Assets".to_string(), root.clone())];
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
                if !name.starts_with('.') {
                    subdirs.push((name, p));
                }
            }
        }
    }
    subdirs.sort_by(|a, b| a.0.to_ascii_lowercase().cmp(&b.0.to_ascii_lowercase()));

    let has_children = !subdirs.is_empty();
    let is_collapsed = collapsed.contains(&uid);

    rows.push(TreeRow {
        id: uid,
        label,
        icon: if is_collapsed || !has_children {
            Icon::Folder
        } else {
            Icon::FolderOpen
        },
        icon_color: ACCENT_FOLDER,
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
            scan_dir_recursive(&sub_path, sub_name, depth + 1, collapsed, rows, map);
        }
    }
}

fn asset_visuals(path: &Path, is_dir: bool) -> (&'static str, Icon, u32) {
    if is_dir {
        return ("DIR", Icon::Folder, ACCENT_FOLDER);
    }
    let ext = path
        .extension()
        .map(|s| s.to_string_lossy().to_ascii_lowercase())
        .unwrap_or_default();
    match ext.as_str() {
        "ixscene" => ("SCN", Icon::Globe, ACCENT_PREFAB),
        "ixmat" => ("MAT", Icon::Sparkles, ACCENT_MATERIAL),
        "skmesh" => ("SK MSH", Icon::Box, ACCENT_SKELETAL_MESH),
        "mesh" => ("S MSH", Icon::Box, ACCENT_STATIC_MESH),
        "ixskel" => ("SKEL", Icon::LayoutGrid, ACCENT_SKELETON),
        "ixprefab" => ("PFB", Icon::Package, ACCENT_PREFAB),
        "ixanim" | "ixanimctrl" => ("ANM", Icon::Activity, ACCENT_ANIMATION),
        "ixwdgt" => ("WGT", Icon::LayoutGrid, ACCENT_WIDGET),
        "lua" => ("LUA", Icon::Code, ACCENT_SCRIPT_LUA),
        "cs" => ("CS", Icon::Code, ACCENT_SCRIPT_CS),
        "fbx" | "gltf" | "glb" | "obj" => ("MDL", Icon::Box, ACCENT_SOURCE_MESH),
        "png" | "jpg" | "jpeg" | "tga" | "hdr" | "exr" => ("TEX", Icon::Image, ACCENT_MATERIAL),
        "wav" | "ogg" | "mp3" => ("AUD", Icon::Volume2, ACCENT_AUDIO),
        _ => ("DAT", Icon::File, ACCENT_UNKONW_FILES),
    }
}

fn self_parent_dir(cur: &Option<PathBuf>) -> Option<PathBuf> {
    cur.as_ref().and_then(|p| p.parent().map(|pp| pp.to_path_buf()))
}

fn collect_entries_in_dir(dir: &Path, recursive: bool, out: &mut Vec<AssetEntry>) {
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
        if is_dir && recursive {
            collect_entries_in_dir(&path, true, out);
            continue;
        }
        let (tag, icon, accent) = asset_visuals(&path, is_dir);
        out.push(AssetEntry {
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
) -> Vec<MenuItem> {
    let make_create = |label: &'static str, kind: &'static str, ico: Icon| {
        let d = dir.clone();
        let e = engine.clone();
        let r = needs_rescan.clone();
        MenuItem::action(label, move |_, cx| {
            let dir_str = d.to_string_lossy();
            let _ = e.borrow().create_asset(kind, &dir_str, label);
            *r.borrow_mut() = true;
            notify_editor_views(EditorViewKind::ContentBrowser, cx);
            notify_editor_views(EditorViewKind::AssetRegistry, cx);
        })
        .with_icon(ico, None)
    };

    let d_fld = dir.clone();
    let e_fld = engine.clone();
    let o_fld = overlay.clone();
    let r_fld = needs_rescan.clone();

    vec![
        MenuItem::action("New Folder...", move |win, cx| {
            ContentBrowserPanel::open_new_folder_modal(
                d_fld.clone(),
                e_fld.clone(),
                o_fld.clone(),
                r_fld.clone(),
                win,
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
                make_create("Animator Controller 2D", "AnimatorController2D", Icon::Activity),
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
        make_create("Terrain Data", "Terrain", Icon::Map),
        MenuItem::Separator,
        make_create("Lua Script", "LuaScript", Icon::Code),
        make_create("C# Script", "CSharpScript", Icon::Code),
    ]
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
