use std::cell::{Cell, RefCell};
use std::collections::HashMap;
use std::rc::Rc;
use std::time::Instant;

use gpui::{
    AnyElement, App, Bounds, Context, Entity, FocusHandle, Focusable, IntoElement, KeyDownEvent,
    KeyUpEvent, ModifiersChangedEvent, MouseButton, MouseDownEvent, MouseMoveEvent, ParentElement,
    PathPromptOptions, Pixels, Point, Render, Styled, Window, WindowsSharedSurface, canvas, div,
    prelude::*, px, relative,
};

use crate::engine::{
    ADDABLE_COMPONENTS, EngineBridge, HierarchyNodeJson, SceneState, count_entities_in_tree,
    get_or_init_engine,
};
use crate::layout_persistence::{
    EditorWindowsState, load_and_apply_editor_states, load_editor_layout, save_editor_layout,
    save_editor_states,
};
use crate::panels::asset_editors::AssetEditorPanel;
use crate::panels::asset_importer::{AssetImporterState, render_asset_importer_modal};
use crate::panels::asset_registry::AssetRegistryPanel;
use crate::panels::console::ConsolePanel;
use crate::panels::content_browser::ContentBrowserPanel;
use crate::panels::game_viewport::GameViewportPanel;
use crate::panels::hierarchy::HierarchyPanel;
use crate::panels::inspector::{InspectorPanel, InspectorTarget};
use crate::panels::menu_bar::{
    MenuBarOverlayContext, MenuCommand, MenuTriggerBounds, TopMenu, new_menu_trigger_bounds,
    render_menu_bar_overlay,
};
use crate::panels::network_panel::NetworkPanel;
use crate::panels::project_settings::{ProjectSettingsState, render_project_settings_modal};
use crate::panels::scene_renderer::SceneRendererPanel;
use crate::panels::status_bar::render_status_bar;
use crate::panels::viewport::{ViewportPanel, gpui_key_to_sdl, gpui_mods_to_sdl};
use crate::ui::context_menu::MenuItem;
use crate::ui::controls::{ButtonSize, ButtonVariant, icon_button, ui_button};
use crate::ui::dock::{
    DockDropZone, DockNode, EditorLayoutConfig, PanelId, SplitAxis, WorkspaceLayout,
};
use crate::ui::drag_number::{
    commit_global_numeric_edit, handle_global_numeric_mouse_move, handle_global_numeric_mouse_up,
    is_global_numeric_focused,
};
use crate::ui::icons::{Icon, lucide_icon};
use crate::ui::modal::ModalState;
use crate::ui::overlay::{DragGhostState, OverlayState, render_overlay_layer};
use crate::ui::scrollbar::{handle_global_scrollbar_mouse_move, handle_global_scrollbar_mouse_up};
use crate::ui::theme::{
    ACCENT_PREFAB, BACKDROP_DIM, BG, BORDER, BORDER_STRONG, BORDER_SUBTLE, BTN_BG, BTN_HOVER,
    DROP_HIGHLIGHT, DROP_LINE, FONT_UI, HEADER_BG, PANEL_BG, POPOVER_BG, RADIUS_LG, RADIUS_MD,
    RADIUS_SM, SURFACE, TEXT, TEXT_MUTED, TEXT_SECONDARY, WORKSPACE_BAR_H, c, ca, font_md, font_sm,
    font_xs, shadow_modal,
};

#[derive(Clone, Debug)]
struct ActiveSplitterDrag {
    path: Vec<usize>,
    splitter_idx: usize,
    axis: SplitAxis,
    last_pos: f32,
    container_extent: f32,
}

#[derive(Clone, Debug)]
struct ActiveTabDrag {
    panel: PanelId,
    start_pos: Point<Pixels>,
    dragging: bool,
    hover_target: Option<(u64, DockDropZone)>,
}

pub struct EditorWorkspace {
    engine: Rc<RefCell<EngineBridge>>,
    overlay: Rc<RefCell<OverlayState>>,
    inspector_target: Rc<RefCell<InspectorTarget>>,
    hierarchy_panel: Entity<HierarchyPanel>,
    viewport_panel: Entity<ViewportPanel>,
    game_viewport_panel: Entity<GameViewportPanel>,
    scene_renderer_panel: Entity<SceneRendererPanel>,
    asset_registry_panel: Entity<AssetRegistryPanel>,
    network_panel: Entity<NetworkPanel>,
    console_panel: Entity<ConsolePanel>,
    project_settings_state: Rc<RefCell<ProjectSettingsState>>,
    asset_importer_state: Rc<RefCell<AssetImporterState>>,
    inspectors: HashMap<u8, Entity<InspectorPanel>>,
    content_browsers: HashMap<u8, Entity<ContentBrowserPanel>>,
    asset_editors: HashMap<u64, Entity<AssetEditorPanel>>,
    pending_close_asset: Option<u64>,
    shared_surface: Option<WindowsSharedSurface>,
    game_shared_surface: Option<WindowsSharedSurface>,
    modal_blocking: Rc<Cell<bool>>,
    hierarchy_cache: Vec<HierarchyNodeJson>,
    last_scene_revision: u64,
    last_tick: Instant,
    focus_handle: FocusHandle,
    layout: EditorLayoutConfig,
    menu_trigger_bounds: MenuTriggerBounds,
    active_top_menu: Rc<RefCell<Option<TopMenu>>>,
    split_bounds: Rc<RefCell<HashMap<Vec<usize>, Bounds<Pixels>>>>,
    group_bounds: Rc<RefCell<HashMap<u64, Bounds<Pixels>>>>,
    active_splitter_drag: Option<ActiveSplitterDrag>,
    active_tab_drag: Option<ActiveTabDrag>,
    closing: bool,
    last_project_dir: Option<String>,
}

impl EditorWorkspace {
    pub fn new(
        window: &mut Window,
        startup_project: Option<String>,
        cx: &mut Context<Self>,
    ) -> Self {
        let engine = get_or_init_engine(900, 640);
        if let Some(proj_path) = startup_project {
            let ok = engine.borrow_mut().project_open(&proj_path);
            log::info!("Startup project '{}' open -> {}", proj_path, ok);
        }

        let overlay = Rc::new(RefCell::new(OverlayState::default()));
        let inspector_target = Rc::new(RefCell::new(InspectorTarget::None));
        let modal_blocking = Rc::new(Cell::new(false));

        let hierarchy_panel = cx.new(|_| {
            let mut h = HierarchyPanel::new(engine.clone(), inspector_target.clone());
            h.set_overlay(overlay.clone());
            h
        });
        let viewport_panel = cx.new(|cx| {
            let mut v = ViewportPanel::new(engine.clone(), inspector_target.clone(), cx);
            v.set_overlay(overlay.clone());
            v.set_modal_blocking(modal_blocking.clone());
            v
        });
        let console_panel = cx.new(|_| {
            let mut con = ConsolePanel::new(engine.clone());
            con.set_overlay(overlay.clone());
            con
        });
        let game_viewport_panel = cx.new(|_| {
            let mut gv = GameViewportPanel::new(engine.clone());
            gv.set_overlay(overlay.clone());
            gv
        });
        let scene_renderer_panel = cx.new(|_| SceneRendererPanel::new(engine.clone()));
        let ws_weak_ar = cx.entity().downgrade();
        let asset_registry_panel = cx.new(|_| {
            let mut ar = AssetRegistryPanel::new(engine.clone());
            let w = ws_weak_ar.clone();
            ar.set_on_open_asset(Rc::new(move |handle, _win, cx| {
                if let Some(ws) = w.upgrade() {
                    ws.update(cx, |this, cx| this.open_asset_editor(handle, cx));
                }
            }));
            ar
        });
        let network_panel = cx.new(|_| NetworkPanel::new(engine.clone()));
        let project_settings_state = Rc::new(RefCell::new(ProjectSettingsState::default()));
        let asset_importer_state = Rc::new(RefCell::new(AssetImporterState::default()));

        let mut inspectors = HashMap::new();
        let ws_weak_i0 = cx.entity().downgrade();
        inspectors.insert(
            0,
            cx.new(|_| {
                let mut insp = InspectorPanel::new(engine.clone(), inspector_target.clone());
                insp.set_overlay(overlay.clone());
                let w = ws_weak_i0.clone();
                insp.set_on_spawn(Rc::new(move |win, cx| {
                    if let Some(ws) = w.upgrade() {
                        ws.update(cx, |this, cx| {
                            this.execute_command(MenuCommand::AddInspector, win, cx);
                        });
                    }
                }));
                insp
            }),
        );

        let mut content_browsers = HashMap::new();
        let ws_weak_cb0 = cx.entity().downgrade();
        content_browsers.insert(
            0,
            cx.new(|_| {
                let mut cb = ContentBrowserPanel::new(engine.clone(), inspector_target.clone());
                cb.set_overlay(overlay.clone());
                cb.set_importer(asset_importer_state.clone());
                let w = ws_weak_cb0.clone();
                cb.set_on_open_asset(Rc::new(move |handle, _win, cx| {
                    if let Some(ws) = w.upgrade() {
                        ws.update(cx, |this, cx| this.open_asset_editor(handle, cx));
                    }
                }));
                cb.sync_project_root();
                cb
            }),
        );

        let project_dir = engine.borrow().project_directory();
        let mut layout = load_editor_layout(project_dir.as_deref());
        Self::sanitize_layout(&mut layout);

        if let Some(proj) = &project_dir {
            let _ = load_and_apply_editor_states(proj, &engine.borrow());
            let _ = engine.borrow().load_game_settings();
        }

        let hierarchy_cache = engine.borrow().scene_hierarchy();
        let initial_revision = engine.borrow().scene_revision();
        let entity_count = count_entities_in_tree(&hierarchy_cache);
        let cb_count = content_browsers
            .get(&0)
            .map(|cb| cb.read(cx).entry_count())
            .unwrap_or(0);
        log::info!(
            "Initial workspace state: {} entities in hierarchy, {} entries in Content Browser",
            entity_count,
            cb_count
        );

        let title = match engine.borrow().project_name() {
            Some(name) => format!("Ignite Editor — {name}"),
            None => "Ignite Editor".to_string(),
        };
        window.set_window_title(&title);

        let focus_handle = cx.focus_handle();
        window.focus(&focus_handle, cx);

        let ws_weak = cx.entity().downgrade();
        window.on_window_should_close(cx, move |win, cx| {
            if let Some(ws) = ws_weak.upgrade() {
                ws.update(cx, |this, _| {
                    this.persist_all_state(Some(win));
                    this.closing = true;
                });
            }
            true
        });

        let now = Instant::now();
        Self {
            engine,
            overlay,
            inspector_target,
            hierarchy_panel,
            viewport_panel,
            game_viewport_panel,
            scene_renderer_panel,
            asset_registry_panel,
            network_panel,
            console_panel,
            project_settings_state,
            asset_importer_state,
            inspectors,
            content_browsers,
            asset_editors: HashMap::new(),
            pending_close_asset: None,
            shared_surface: None,
            game_shared_surface: None,
            modal_blocking,
            hierarchy_cache,
            last_scene_revision: initial_revision,
            last_tick: now,
            focus_handle,
            layout,
            menu_trigger_bounds: new_menu_trigger_bounds(),
            active_top_menu: Rc::new(RefCell::new(None)),
            split_bounds: Rc::new(RefCell::new(HashMap::new())),
            group_bounds: Rc::new(RefCell::new(HashMap::new())),
            active_splitter_drag: None,
            active_tab_drag: None,
            closing: false,
            last_project_dir: project_dir,
        }
    }

    fn sanitize_layout(layout: &mut EditorLayoutConfig) {
        if layout.workspaces.is_empty() {
            layout
                .workspaces
                .push(WorkspaceLayout::default_workspace("Workspace 1"));
        }
        if layout.active_workspace >= layout.workspaces.len() {
            layout.active_workspace = layout.workspaces.len() - 1;
        }
        for ws in &mut layout.workspaces {
            ws.root.prune();
        }
    }

    fn active_workspace(&self) -> &WorkspaceLayout {
        let idx = self
            .layout
            .active_workspace
            .min(self.layout.workspaces.len().saturating_sub(1));
        &self.layout.workspaces[idx]
    }

    fn active_workspace_mut(&mut self) -> &mut WorkspaceLayout {
        let idx = self
            .layout
            .active_workspace
            .min(self.layout.workspaces.len().saturating_sub(1));
        &mut self.layout.workspaces[idx]
    }

    fn ensure_inspector(&mut self, slot: u8, cx: &mut Context<Self>) -> Entity<InspectorPanel> {
        if let Some(ent) = self.inspectors.get(&slot) {
            return ent.clone();
        }
        let ws_weak = cx.entity().downgrade();
        let ent = cx.new(|_| {
            let mut insp = InspectorPanel::new(self.engine.clone(), self.inspector_target.clone());
            insp.set_overlay(self.overlay.clone());
            insp.set_on_spawn(Rc::new(move |win, cx| {
                if let Some(ws) = ws_weak.upgrade() {
                    ws.update(cx, |this, cx| {
                        this.execute_command(MenuCommand::AddInspector, win, cx);
                    });
                }
            }));
            insp
        });
        self.inspectors.insert(slot, ent.clone());
        ent
    }

    fn ensure_content_browser(
        &mut self,
        slot: u8,
        cx: &mut Context<Self>,
    ) -> Entity<ContentBrowserPanel> {
        if let Some(ent) = self.content_browsers.get(&slot) {
            return ent.clone();
        }
        let ws_weak = cx.entity().downgrade();
        let ent = cx.new(|_| {
            let mut cb =
                ContentBrowserPanel::new(self.engine.clone(), self.inspector_target.clone());
            cb.set_overlay(self.overlay.clone());
            cb.set_importer(self.asset_importer_state.clone());
            let w = ws_weak.clone();
            cb.set_on_open_asset(Rc::new(move |handle, _win, cx| {
                if let Some(ws) = w.upgrade() {
                    ws.update(cx, |this, cx| this.open_asset_editor(handle, cx));
                }
            }));
            cb.sync_project_root();
            cb
        });
        self.content_browsers.insert(slot, ent.clone());
        ent
    }

    fn sync_all_content_browsers(&self, cx: &mut Context<Self>) {
        for cb in self.content_browsers.values() {
            cb.update(cx, |p, _| p.sync_project_root());
        }
    }

    fn current_windows_state(&self) -> EditorWindowsState {
        let mut open = Vec::new();
        self.active_workspace().root.collect_panels(&mut open);
        EditorWindowsState {
            console: open.contains(&PanelId::Console),
            network: open.contains(&PanelId::Network),
            scene_renderer: open.contains(&PanelId::SceneRenderer),
            gameplay_viewport: open.contains(&PanelId::GameViewport),
        }
    }

    fn persist_all_state(&mut self, window: Option<&Window>) {
        if let Some(win) = window {
            let vp = win.viewport_size();
            self.layout.window_width = f32::from(vp.width).max(640.0);
            self.layout.window_height = f32::from(vp.height).max(480.0);
        }
        let eng = self.engine.borrow();
        let proj_dir = eng.project_directory();
        save_editor_layout(proj_dir.as_deref(), &self.layout);
        if let Some(proj) = &proj_dir {
            save_editor_states(proj, &eng, self.current_windows_state());
            let _ = eng.save_game_settings();
        }
    }

    pub fn open_asset_editor(&mut self, handle: u64, cx: &mut Context<Self>) {
        if handle == 0 {
            return;
        }
        if !self.engine.borrow().asset_editor_open(handle) {
            log::warn!("Failed to open asset editor for handle {handle}");
            return;
        }
        if !self.asset_editors.contains_key(&handle) {
            let eng = self.engine.clone();
            let ov = self.overlay.clone();
            let ent = cx.new(|_| AssetEditorPanel::new(handle, eng, ov));
            self.asset_editors.insert(handle, ent);
        }
        self.active_workspace_mut()
            .root
            .open_tab_with(PanelId::Viewport, PanelId::AssetEditor(handle));
        cx.notify();
    }

    fn close_asset_editor_tab(&mut self, handle: u64, save: bool, cx: &mut Context<Self>) {
        self.engine.borrow().asset_editor_close(handle, save);
        self.asset_editors.remove(&handle);
        self.active_workspace_mut()
            .root
            .remove_panel(PanelId::AssetEditor(handle));
        self.active_workspace_mut().root.prune();
        self.pending_close_asset = None;
        cx.notify();
    }

    fn active_asset_editor_handle(&self) -> Option<u64> {
        fn find_active(node: &DockNode) -> Option<u64> {
            match node {
                DockNode::Tabs { tabs, active, .. } => {
                    if let Some(PanelId::AssetEditor(h)) = tabs.get((*active).min(tabs.len().saturating_sub(1))) {
                        Some(*h)
                    } else {
                        None
                    }
                }
                DockNode::Split { children, .. } => children.iter().find_map(|c| find_active(&c.node)),
            }
        }
        find_active(&self.active_workspace().root)
    }

    fn is_modal_active(&self) -> bool {
        self.overlay.borrow().modal.is_some()
            || self.project_settings_state.borrow().is_open
            || self.asset_importer_state.borrow().is_open
            || self.pending_close_asset.is_some()
    }

    fn is_text_input_focused(&self, window: &Window, cx: &App) -> bool {
        let mut handles: Vec<FocusHandle> = Vec::new();
        handles.extend(self.hierarchy_panel.read(cx).focus_handles(cx));
        handles.extend(self.console_panel.read(cx).focus_handles(cx));
        handles.extend(self.network_panel.read(cx).focus_handles(cx));
        for cb in self.content_browsers.values() {
            handles.extend(cb.read(cx).focus_handles(cx));
        }
        for insp in self.inspectors.values() {
            handles.extend(insp.read(cx).focus_handles(cx));
        }
        if let Some(modal) = &self.overlay.borrow().modal {
            if let Some(inp) = &modal.input {
                handles.push(inp.read(cx).focus_handle.clone());
            }
        }
        handles.into_iter().any(|fh| fh.is_focused(window))
            || is_global_numeric_focused(window, cx)
    }

    fn tick_frame(&mut self, _window: &mut Window, cx: &mut Context<Self>) {
        if self.closing {
            return;
        }

        let now = Instant::now();
        let dt = (now - self.last_tick).as_secs_f32();
        self.last_tick = now;

        let is_dragging_splitter = self.active_splitter_drag.is_some();
        if let Some((rw, rh)) = self
            .viewport_panel
            .update(cx, |vp, _| vp.take_ready_resize(now, is_dragging_splitter))
        {
            self.engine.borrow_mut().resize(rw, rh);
        }

        let game_vp_open = self.active_workspace().root.contains_panel(PanelId::GameViewport);
        self.engine.borrow().game_viewport_set_active(game_vp_open);
        if game_vp_open {
            if let Some((gw, gh)) = self
                .game_viewport_panel
                .update(cx, |gv, _| gv.take_ready_resize(now, is_dragging_splitter))
            {
                self.engine.borrow().game_viewport_resize(gw, gh);
            }
        }

        let (surface_opt, hierarchy_dirty, selected_opt) = self.engine.borrow_mut().tick(dt);
        if surface_opt.is_some() {
            self.shared_surface = surface_opt;
        }
        if game_vp_open {
            if let Some(gs) = self.engine.borrow().game_viewport_shared_surface() {
                self.game_shared_surface = Some(gs);
            }
        } else {
            self.game_shared_surface = None;
        }
        if let Some(uuid) = selected_opt {
            *self.inspector_target.borrow_mut() = if uuid == 0 {
                InspectorTarget::None
            } else {
                InspectorTarget::Entity(uuid)
            };
        }

        let reveal_opt = self.overlay.borrow_mut().pending_reveal_asset.take();
        if let Some(reveal_handle) = reveal_opt {
            let abs_opt = self.engine.borrow().project_asset_abs_path(reveal_handle);
            if let Some(abs_path) = abs_opt {
                if !self
                    .active_workspace_mut()
                    .root
                    .focus_panel(PanelId::ContentBrowser(0))
                {
                    self.active_workspace_mut()
                        .root
                        .add_panel_fallback(PanelId::ContentBrowser(0));
                }
                let cb = self.ensure_content_browser(0, cx);
                cb.update(cx, |panel, cx| panel.reveal_asset_path(abs_path, cx));
                cx.notify();
            }
        }

        let rev = self.engine.borrow().scene_revision();
        let revision_changed = rev != self.last_scene_revision;
        let current_proj = self.engine.borrow().project_directory();
        let project_changed = current_proj != self.last_project_dir;

        if hierarchy_dirty || revision_changed || self.engine.borrow().scene_state() != SceneState::Edit
        {
            self.last_scene_revision = rev;
            self.hierarchy_cache = self.engine.borrow().scene_hierarchy();
        }
        if project_changed {
            self.last_project_dir = current_proj;
            self.sync_all_content_browsers(cx);
        }

        if revision_changed || hierarchy_dirty || selected_opt.is_some() {
            self.console_panel.update(cx, |_, cx| cx.notify());
            self.hierarchy_panel.update(cx, |_, cx| cx.notify());
            for insp in self.inspectors.values() {
                insp.update(cx, |_, cx| cx.notify());
            }
        }

        self.viewport_panel.update(cx, |_, cx| cx.notify());
        cx.notify();
    }

    fn create_light_entity(&mut self, name: &str, comp_id: i32) {
        let new_id = {
            let mut eng = self.engine.borrow_mut();
            let id = eng.create_entity(name, 0);
            if let Some(uid) = id {
                eng.add_component(uid, comp_id);
            }
            id
        };
        if let Some(uid) = new_id {
            *self.inspector_target.borrow_mut() = InspectorTarget::Entity(uid);
        }
        self.hierarchy_cache = self.engine.borrow().scene_hierarchy();
    }

    fn execute_command(&mut self, cmd: MenuCommand, window: &mut Window, cx: &mut Context<Self>) {
        self.overlay.borrow_mut().close_context_menu();
        *self.active_top_menu.borrow_mut() = None;

        match cmd {
            MenuCommand::NewScene => {
                self.engine.borrow_mut().scene_new();
                *self.inspector_target.borrow_mut() = InspectorTarget::None;
                self.hierarchy_cache = self.engine.borrow().scene_hierarchy();
            }
            MenuCommand::OpenScene => {
                let initial_dir = self
                    .engine
                    .borrow()
                    .project_asset_directory()
                    .or_else(|| self.engine.borrow().project_directory())
                    .map(std::path::PathBuf::from)
                    .unwrap_or_else(|| std::env::current_dir().unwrap_or_default());
                let rx = cx.prompt_for_paths(PathPromptOptions {
                    files: true,
                    directories: false,
                    multiple: false,
                    prompt: Some("Open Scene (.ixscene)".into()),
                });
                let _ = initial_dir;
                cx.spawn(async move |this, cx| match rx.await {
                    Ok(Ok(Some(paths))) => {
                        if let Some(path) = paths.into_iter().next() {
                            let _ = this.update(cx, |ws, cx| {
                                ws.engine
                                    .borrow_mut()
                                    .scene_open(&path.to_string_lossy());
                                *ws.inspector_target.borrow_mut() = InspectorTarget::None;
                                ws.hierarchy_cache = ws.engine.borrow().scene_hierarchy();
                                cx.notify();
                            });
                        }
                    }
                    Ok(Err(err)) => log::error!("Open Scene dialog failed: {err}"),
                    _ => {}
                })
                .detach();
            }
            MenuCommand::SaveScene => {
                self.engine.borrow().scene_save();
            }
            MenuCommand::SaveSceneAs => {
                let initial_dir = self
                    .engine
                    .borrow()
                    .project_asset_directory()
                    .or_else(|| self.engine.borrow().project_directory())
                    .map(std::path::PathBuf::from)
                    .unwrap_or_else(|| std::env::current_dir().unwrap_or_default());
                let rx = cx.prompt_for_new_path(&initial_dir, Some("Untitled.ixscene"));
                cx.spawn(async move |this, cx| match rx.await {
                    Ok(Ok(Some(path))) => {
                        let _ = this.update(cx, |ws, cx| {
                            ws.engine
                                .borrow()
                                .scene_save_as(&path.to_string_lossy());
                            cx.notify();
                        });
                    }
                    Ok(Err(err)) => log::error!("Save Scene As dialog failed: {err}"),
                    _ => {}
                })
                .detach();
            }
            MenuCommand::NewProject => {
                let rx = cx.prompt_for_paths(PathPromptOptions {
                    files: false,
                    directories: true,
                    multiple: false,
                    prompt: Some("Select New Project Folder".into()),
                });
                cx.spawn(async move |this, cx| match rx.await {
                    Ok(Ok(Some(paths))) => {
                        if let Some(dir) = paths.into_iter().next() {
                            let name = dir
                                .file_name()
                                .map(|s| s.to_string_lossy().into_owned())
                                .unwrap_or_else(|| "NewProject".to_string());
                            let parent = dir
                                .parent()
                                .map(|p| p.to_string_lossy().into_owned())
                                .unwrap_or_else(|| dir.to_string_lossy().into_owned());
                            let _ = this.update(cx, |ws, cx| {
                                let ok = ws.engine.borrow_mut().project_new(&name, &parent);
                                log::info!("New project '{}' in '{}' -> {}", name, parent, ok);
                                *ws.inspector_target.borrow_mut() = InspectorTarget::None;
                                ws.sync_all_content_browsers(cx);
                                ws.hierarchy_cache = ws.engine.borrow().scene_hierarchy();
                                cx.notify();
                            });
                        }
                    }
                    Ok(Err(err)) => log::error!("New Project dialog failed: {err}"),
                    _ => {}
                })
                .detach();
            }
            MenuCommand::OpenProject => {
                let rx = cx.prompt_for_paths(PathPromptOptions {
                    files: true,
                    directories: false,
                    multiple: false,
                    prompt: Some("Open Ignite Project (.ixproj)".into()),
                });
                let win_entity = cx.entity().clone();
                cx.spawn(async move |_, cx| match rx.await {
                    Ok(Ok(Some(paths))) => {
                        if let Some(path) = paths.into_iter().next() {
                            let _ = win_entity.update(cx, |ws, cx| {
                                let path_str = path.to_string_lossy().into_owned();
                                let ok = ws.engine.borrow_mut().project_open(&path_str);
                                log::info!("Open project '{}' -> {}", path_str, ok);
                                *ws.inspector_target.borrow_mut() = InspectorTarget::None;
                                ws.sync_all_content_browsers(cx);
                                ws.hierarchy_cache = ws.engine.borrow().scene_hierarchy();
                                ws.layout =
                                    load_editor_layout(ws.engine.borrow().project_directory().as_deref());
                                Self::sanitize_layout(&mut ws.layout);
                                if let Some(proj) = ws.engine.borrow().project_directory() {
                                    let _ = load_and_apply_editor_states(&proj, &ws.engine.borrow());
                                    let _ = ws.engine.borrow().load_game_settings();
                                }
                                cx.notify();
                            });
                        }
                    }
                    Ok(Err(err)) => log::error!("Open Project dialog failed: {err}"),
                    _ => {}
                })
                .detach();
            }
            MenuCommand::SaveProject => {
                self.persist_all_state(Some(window));
                self.engine.borrow().project_save();
            }
            MenuCommand::CloseProject => {
                self.persist_all_state(Some(window));
                self.engine.borrow_mut().project_close();
                *self.inspector_target.borrow_mut() = InspectorTarget::None;
                self.sync_all_content_browsers(cx);
                self.hierarchy_cache.clear();
                window.set_window_title("Ignite Editor");
            }
            MenuCommand::Exit => {
                self.persist_all_state(Some(window));
                self.closing = true;
                cx.quit();
            }
            MenuCommand::Undo => {
                self.engine.borrow().undo();
                self.hierarchy_cache = self.engine.borrow().scene_hierarchy();
            }
            MenuCommand::Redo => {
                self.engine.borrow().redo();
                self.hierarchy_cache = self.engine.borrow().scene_hierarchy();
            }
            MenuCommand::Duplicate => {
                let sel = self.engine.borrow().selected_entity;
                if let Some(uid) = sel {
                    if let Some(new_id) = self.engine.borrow_mut().duplicate_entity(uid) {
                        *self.inspector_target.borrow_mut() = InspectorTarget::Entity(new_id);
                        self.hierarchy_cache = self.engine.borrow().scene_hierarchy();
                    }
                }
            }
            MenuCommand::DeleteSelected => {
                let sel = self.engine.borrow().selected_entity;
                if let Some(uid) = sel {
                    if self.engine.borrow_mut().delete_entity(uid) {
                        *self.inspector_target.borrow_mut() = InspectorTarget::None;
                        self.hierarchy_cache = self.engine.borrow().scene_hierarchy();
                    }
                }
            }
            MenuCommand::ToggleVsync => {
                let cur = self.engine.borrow().is_vsync();
                self.engine.borrow().set_vsync(!cur);
            }
            MenuCommand::ToggleHierarchy => self.toggle_panel(PanelId::Hierarchy),
            MenuCommand::ToggleInspector => self.toggle_panel(PanelId::Inspector(0)),
            MenuCommand::ToggleBottom => {
                if self.active_workspace().root.contains_panel(PanelId::ContentBrowser(0)) {
                    self.active_workspace_mut()
                        .root
                        .remove_panel(PanelId::ContentBrowser(0));
                    self.active_workspace_mut().root.remove_panel(PanelId::Console);
                    self.active_workspace_mut().root.prune();
                } else {
                    self.active_workspace_mut()
                        .root
                        .add_panel_fallback(PanelId::ContentBrowser(0));
                    self.active_workspace_mut()
                        .root
                        .add_panel_fallback(PanelId::Console);
                }
            }
            MenuCommand::ShowContentBrowser => {
                if !self.active_workspace_mut().root.focus_panel(PanelId::ContentBrowser(0)) {
                    self.active_workspace_mut()
                        .root
                        .add_panel_fallback(PanelId::ContentBrowser(0));
                }
            }
            MenuCommand::ShowConsole => {
                if !self.active_workspace_mut().root.focus_panel(PanelId::Console) {
                    self.active_workspace_mut()
                        .root
                        .add_panel_fallback(PanelId::Console);
                }
            }
            MenuCommand::TogglePanel(panel) => self.toggle_panel(panel),
            MenuCommand::AddInspector => {
                let next_slot = (0..=15u8)
                    .find(|s| !self.active_workspace().root.contains_panel(PanelId::Inspector(*s)))
                    .unwrap_or(1);
                let panel = PanelId::Inspector(next_slot);
                let _ = self.ensure_inspector(next_slot, cx);
                self.active_workspace_mut().root.add_panel_fallback(panel);
            }
            MenuCommand::AddContentBrowser => {
                let next_slot = (0..=15u8)
                    .find(|s| {
                        !self
                            .active_workspace()
                            .root
                            .contains_panel(PanelId::ContentBrowser(*s))
                    })
                    .unwrap_or(1);
                let panel = PanelId::ContentBrowser(next_slot);
                let _ = self.ensure_content_browser(next_slot, cx);
                self.active_workspace_mut().root.add_panel_fallback(panel);
            }
            MenuCommand::ResetLayout => {
                let name = self.active_workspace().name.clone();
                *self.active_workspace_mut() = WorkspaceLayout::default_workspace(name);
            }
            MenuCommand::WideViewportPreset => {
                let name = self.active_workspace().name.clone();
                *self.active_workspace_mut() = WorkspaceLayout::wide_viewport_workspace(name);
            }
            MenuCommand::SetNavMode(mode) => self.engine.borrow_mut().set_navigation_mode(mode),
            MenuCommand::SetGizmoOp(op) => self.engine.borrow_mut().set_gizmo_operation(op),
            MenuCommand::ToggleSnap => {
                let cur = self.engine.borrow().snap_enabled;
                self.engine.borrow_mut().set_snap_enabled(!cur);
            }
            MenuCommand::CreateDirectionalLight => {
                let cid = ADDABLE_COMPONENTS
                    .iter()
                    .find(|(lbl, _, _)| *lbl == "Directional Light")
                    .map(|(_, _, id)| *id)
                    .unwrap_or(13);
                self.create_light_entity("Directional Light", cid);
            }
            MenuCommand::CreatePointLight => {
                let cid = ADDABLE_COMPONENTS
                    .iter()
                    .find(|(lbl, _, _)| *lbl == "Point Light")
                    .map(|(_, _, id)| *id)
                    .unwrap_or(27);
                self.create_light_entity("Point Light", cid);
            }
            MenuCommand::CreateSpotLight => {
                let cid = ADDABLE_COMPONENTS
                    .iter()
                    .find(|(lbl, _, _)| *lbl == "Spot Light")
                    .map(|(_, _, id)| *id)
                    .unwrap_or(28);
                self.create_light_entity("Spot Light", cid);
            }
            MenuCommand::BakeGI => {
                self.engine.borrow().start_gi_bake();
            }
            MenuCommand::BakeReflectionProbes => {
                self.engine.borrow().bake_reflection_probes();
            }
            MenuCommand::ClearGIBakedData => {
                self.engine.borrow().clear_gi_baked_data();
            }
            MenuCommand::CancelGIBake => {
                self.engine.borrow().cancel_gi_bake();
            }
            MenuCommand::OpenProjectSettings => {
                self.project_settings_state.borrow_mut().is_open = true;
            }
            MenuCommand::OpenAssetImporter => {
                self.asset_importer_state
                    .borrow_mut()
                    .open(None, &self.engine.borrow());
            }
            MenuCommand::BuildScript | MenuCommand::RebuildScript => {
                let rebuild = matches!(cmd, MenuCommand::RebuildScript);
                let proj_dir = self.engine.borrow().project_directory();
                if let Some(proj_dir) = proj_dir {
                    cx.spawn(async move |this, cx| {
                        let output = cx
                            .background_executor()
                            .spawn(async move {
                                let mut command = std::process::Command::new("dotnet");
                                command.arg("build");
                                if rebuild {
                                    command.arg("--no-incremental");
                                }
                                command.current_dir(&proj_dir).output()
                            })
                            .await;
                        let _ = this.update(cx, |_, cx| {
                            let msg = match output {
                                Ok(out) if out.status.success() => {
                                    "Script build succeeded.".to_string()
                                }
                                Ok(out) => format!(
                                    "Script build failed ({}): {}",
                                    out.status,
                                    String::from_utf8_lossy(&out.stderr)
                                ),
                                Err(err) => format!("Failed to invoke dotnet build: {err}"),
                            };
                            log::info!("{msg}");
                            cx.notify();
                        });
                    })
                    .detach();
                } else {
                    log::warn!("Cannot build scripts: no project is currently open.");
                }
            }
        }
        cx.notify();
    }

    fn toggle_panel(&mut self, panel: PanelId) {
        if panel == PanelId::Viewport && self.active_workspace().root.contains_panel(panel) {
            // Keep main Viewport open via View menu only if adding, or allow focus
            self.active_workspace_mut().root.focus_panel(panel);
            return;
        }
        if self.active_workspace().root.contains_panel(panel) {
            self.active_workspace_mut().root.remove_panel(panel);
            self.active_workspace_mut().root.prune();
        } else {
            self.active_workspace_mut().root.add_panel_fallback(panel);
        }
    }

    fn on_global_key_down(
        &mut self,
        ev: &KeyDownEvent,
        window: &mut Window,
        cx: &mut Context<Self>,
    ) {
        let key = ev.keystroke.key.as_str();
        let mods = &ev.keystroke.modifiers;

        if key == "escape" {
            if self.pending_close_asset.take().is_some() {
                cx.notify();
                return;
            }
            if self.project_settings_state.borrow().is_open {
                self.project_settings_state.borrow_mut().is_open = false;
                cx.notify();
                return;
            }
            if self.asset_importer_state.borrow().is_open {
                self.asset_importer_state.borrow_mut().is_open = false;
                cx.notify();
                return;
            }
            if self.overlay.borrow_mut().dismiss_top() {
                *self.active_top_menu.borrow_mut() = None;
                cx.notify();
                return;
            }
            if !self.is_text_input_focused(window, cx) {
                self.engine.borrow_mut().set_gizmo_operation(-1);
                cx.notify();
            }
            return;
        }

        if self.is_modal_active() {
            return;
        }

        if mods.control && key == "z" && !self.is_text_input_focused(window, cx) {
            if let Some(ah) = self.active_asset_editor_handle() {
                if let Some(ed) = self.asset_editors.get(&ah).cloned() {
                    ed.update(cx, |p, cx| p.trigger_undo(cx));
                    cx.notify();
                    return;
                }
            }
            self.engine.borrow().undo();
            self.hierarchy_cache = self.engine.borrow().scene_hierarchy();
            cx.notify();
            return;
        }
        if mods.control && key == "y" && !self.is_text_input_focused(window, cx) {
            if let Some(ah) = self.active_asset_editor_handle() {
                if let Some(ed) = self.asset_editors.get(&ah).cloned() {
                    ed.update(cx, |p, cx| p.trigger_redo(cx));
                    cx.notify();
                    return;
                }
            }
            self.engine.borrow().redo();
            self.hierarchy_cache = self.engine.borrow().scene_hierarchy();
            cx.notify();
            return;
        }
        if mods.control && key == "s" {
            if let Some(ah) = self.active_asset_editor_handle() {
                if let Some(ed) = self.asset_editors.get(&ah).cloned() {
                    ed.update(cx, |p, cx| p.trigger_save(cx));
                    cx.notify();
                    return;
                }
            }
            self.engine.borrow().scene_save();
            self.persist_all_state(Some(window));
            cx.notify();
            return;
        }
        if mods.control && key == "d" && !self.is_text_input_focused(window, cx) {
            let sel = self.engine.borrow().selected_entity;
            if let Some(uid) = sel {
                if let Some(new_id) = self.engine.borrow_mut().duplicate_entity(uid) {
                    *self.inspector_target.borrow_mut() = InspectorTarget::Entity(new_id);
                    self.hierarchy_cache = self.engine.borrow().scene_hierarchy();
                    cx.notify();
                }
            }
            return;
        }

        // Guard single-key viewport/hierarchy shortcuts whenever typing or modal/popover is active
        if self.overlay.borrow().has_blocking_overlay() || self.is_text_input_focused(window, cx) {
            return;
        }

        let cam_dragging = self.viewport_panel.read(cx).is_camera_dragging();
        let nav_mode = self.engine.borrow().nav_mode;
        let scene_playing = self.engine.borrow().scene_state() != SceneState::Edit;
        if let Some(sdl_code) = gpui_key_to_sdl(key) {
            let mod_mask = gpui_mods_to_sdl(mods);
            if scene_playing
                || cam_dragging
                || matches!(
                    key,
                    "w" | "a" | "s" | "d" | "shift" | "lshift" | "control" | "lctrl" | "alt" | "lalt" | "space"
                )
            {
                self.engine.borrow().inject_key(sdl_code, true, mod_mask, false);
            }
        }
        if nav_mode == 1 && cam_dragging {
            return;
        }

        if !mods.control && !mods.alt {
            match key {
                "t" => {
                    self.engine.borrow_mut().set_gizmo_operation(0);
                    cx.notify();
                }
                "r" => {
                    self.engine.borrow_mut().set_gizmo_operation(1);
                    cx.notify();
                }
                "e" => {
                    self.engine.borrow_mut().set_gizmo_operation(2);
                    cx.notify();
                }
                "q" => {
                    self.engine.borrow_mut().set_gizmo_operation(3);
                    cx.notify();
                }
                "b" => {
                    self.engine.borrow_mut().set_gizmo_operation(4);
                    cx.notify();
                }
                "f" => {
                    if let Some(ah) = self.active_asset_editor_handle() {
                        // Frame the previewed asset by its AABB.
                        self.engine.borrow().asset_editor_action(
                            ah,
                            "focus_preview",
                            &serde_json::json!({}),
                        );
                    } else if !self.engine.borrow().focus_selected_entity() {
                        self.engine.borrow().focus_on_position([0.0, 0.0, 0.0]);
                    }
                    cx.notify();
                }
                "f5" => {
                    let st = self.engine.borrow().scene_state();
                    if st == SceneState::Edit {
                        self.engine.borrow().scene_play();
                    } else {
                        self.engine.borrow().scene_stop();
                    }
                    cx.notify();
                }
                "f6" => {
                    let st = self.engine.borrow().scene_state();
                    if st == SceneState::Edit {
                        self.engine.borrow().scene_simulate();
                    } else {
                        self.engine.borrow().scene_stop();
                    }
                    cx.notify();
                }
                "delete" => {
                    let sel = self.engine.borrow().selected_entity;
                    if let Some(uid) = sel {
                        if self.engine.borrow_mut().delete_entity(uid) {
                            *self.inspector_target.borrow_mut() = InspectorTarget::None;
                            self.hierarchy_cache = self.engine.borrow().scene_hierarchy();
                            cx.notify();
                        }
                    }
                }
                _ => {}
            }
        }
    }

    fn on_global_key_up(
        &mut self,
        ev: &KeyUpEvent,
        window: &mut Window,
        _cx: &mut Context<Self>,
    ) {
        if self.is_modal_active() || self.is_text_input_focused(window, _cx) {
            return;
        }
        let key = ev.keystroke.key.as_str();
        if let Some(sdl_code) = gpui_key_to_sdl(key) {
            let mod_mask = gpui_mods_to_sdl(&ev.keystroke.modifiers);
            self.engine.borrow().inject_key(sdl_code, false, mod_mask, false);
        }
    }

    fn render_workspace_strip(&self, cx: &mut Context<Self>) -> AnyElement {
        let active_idx = self.layout.active_workspace;
        let ws_count = self.layout.workspaces.len();
        let ws_entity = cx.entity().clone();

        div()
            .h(px(WORKSPACE_BAR_H))
            .w_full()
            .px_2()
            .bg(c(BG))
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
                    .gap_1()
                    .children(self.layout.workspaces.iter().enumerate().map(|(idx, ws)| {
                        let is_active = idx == active_idx;
                        let name = ws.name.clone();
                        let ws_name_ctx = name.clone();
                        let ws_ent_ctx = ws_entity.clone();
                        let ov_ctx = self.overlay.clone();

                        div()
                            .id(("ws-tab", idx))
                            .h(px(20.0))
                            .px_2()
                            .rounded(px(RADIUS_SM))
                            .flex()
                            .items_center()
                            .gap_1p5()
                            .text_size(font_xs())
                            .cursor_pointer()
                            .bg(c(if is_active { SURFACE } else { BG }))
                            .border_1()
                            .border_color(c(if is_active { BORDER_STRONG } else { BORDER_SUBTLE }))
                            .text_color(c(if is_active { TEXT } else { TEXT_MUTED }))
                            .hover(|s| {
                                if is_active {
                                    s
                                } else {
                                    s.bg(c(BTN_BG)).text_color(c(TEXT_SECONDARY))
                                }
                            })
                            .on_click(cx.listener(move |this, _, _, cx| {
                                this.layout.active_workspace = idx;
                                cx.notify();
                            }))
                            .on_mouse_down(
                                MouseButton::Right,
                                move |ev: &MouseDownEvent, _, cx| {
                                    cx.stop_propagation();
                                    let w_ren = ws_ent_ctx.clone();
                                    let o_ren = ov_ctx.clone();
                                    let n_ren = ws_name_ctx.clone();
                                    let w_dup = ws_ent_ctx.clone();
                                    let w_rst = ws_ent_ctx.clone();
                                    let w_wide = ws_ent_ctx.clone();
                                    let w_cls = ws_ent_ctx.clone();

                                    let items = vec![
                                        MenuItem::action("Rename Workspace...", move |win, cx| {
                                            let w_ren_m = w_ren.clone();
                                            let modal = ModalState::prompt(
                                                "Rename Workspace",
                                                "Enter workspace tab name:",
                                                "Workspace name",
                                                n_ren.clone(),
                                                "Rename",
                                                move |new_name, _, cx| {
                                                    let clean = new_name.trim();
                                                    if !clean.is_empty() {
                                                        w_ren_m.update(cx, |this, cx| {
                                                            if let Some(w) = this
                                                                .layout
                                                                .workspaces
                                                                .get_mut(idx)
                                                            {
                                                                w.name = clean.to_string();
                                                            }
                                                            cx.notify();
                                                        });
                                                    }
                                                },
                                                win,
                                                cx,
                                            );
                                            o_ren.borrow_mut().open_modal(modal);
                                            cx.refresh_windows();
                                        })
                                        .with_icon(Icon::Pencil, None),
                                        MenuItem::action("Duplicate Workspace", move |_, cx| {
                                            w_dup.update(cx, |this, cx| {
                                                if let Some(src) =
                                                    this.layout.workspaces.get(idx).cloned()
                                                {
                                                    let mut dup = src;
                                                    dup.name = format!("{} (Copy)", dup.name);
                                                    this.layout.workspaces.push(dup);
                                                    this.layout.active_workspace =
                                                        this.layout.workspaces.len() - 1;
                                                    cx.notify();
                                                }
                                            });
                                        })
                                        .with_icon(Icon::Copy, None),
                                        MenuItem::Separator,
                                        MenuItem::action("Reset to Default", move |_, cx| {
                                            w_rst.update(cx, |this, cx| {
                                                if let Some(w) = this.layout.workspaces.get_mut(idx)
                                                {
                                                    let keep_name = w.name.clone();
                                                    *w = WorkspaceLayout::default_workspace(
                                                        keep_name,
                                                    );
                                                }
                                                cx.notify();
                                            });
                                        })
                                        .with_icon(Icon::RefreshCw, None),
                                        MenuItem::action("Wide Viewport Preset", move |_, cx| {
                                            w_wide.update(cx, |this, cx| {
                                                if let Some(w) = this.layout.workspaces.get_mut(idx)
                                                {
                                                    let keep_name = w.name.clone();
                                                    *w = WorkspaceLayout::wide_viewport_workspace(
                                                        keep_name,
                                                    );
                                                }
                                                cx.notify();
                                            });
                                        })
                                        .with_icon(Icon::LayoutGrid, None),
                                        MenuItem::Separator,
                                        MenuItem::action("Close Workspace", move |_, cx| {
                                            w_cls.update(cx, |this, cx| {
                                                if this.layout.workspaces.len() > 1
                                                    && idx < this.layout.workspaces.len()
                                                {
                                                    this.layout.workspaces.remove(idx);
                                                    if this.layout.active_workspace
                                                        >= this.layout.workspaces.len()
                                                    {
                                                        this.layout.active_workspace =
                                                            this.layout.workspaces.len() - 1;
                                                    }
                                                    cx.notify();
                                                }
                                            });
                                        })
                                        .with_icon(Icon::X, None)
                                        .enabled(ws_count > 1)
                                        .destructive(),
                                    ];
                                    ov_ctx.borrow_mut().open_context_menu(ev.position, items);
                                    cx.refresh_windows();
                                },
                            )
                            .child(lucide_icon(
                                Icon::LayoutGrid,
                                10.5,
                                if is_active { ACCENT_PREFAB } else { TEXT_MUTED },
                            ))
                            .child(name)
                            .when(ws_count > 1, |d| {
                                d.child(
                                    div()
                                        .id(("ws-close", idx))
                                        .w(px(14.0))
                                        .h(px(14.0))
                                        .rounded(px(3.0))
                                        .flex()
                                        .items_center()
                                        .justify_center()
                                        .hover(|s| s.bg(c(BTN_HOVER)))
                                        .on_mouse_down(MouseButton::Left, |_, _, cx| {
                                            cx.stop_propagation();
                                        })
                                        .on_click(cx.listener(move |this, _, _, cx| {
                                            if this.layout.workspaces.len() > 1
                                                && idx < this.layout.workspaces.len()
                                            {
                                                this.layout.workspaces.remove(idx);
                                                if this.layout.active_workspace
                                                    >= this.layout.workspaces.len()
                                                {
                                                    this.layout.active_workspace =
                                                        this.layout.workspaces.len() - 1;
                                                }
                                                cx.notify();
                                            }
                                        }))
                                        .child(lucide_icon(Icon::X, 9.5, TEXT_MUTED)),
                                )
                            })
                    }))
                    .child(
                        icon_button("ws-add", Icon::Plus, false, 18.0).on_click(cx.listener(
                            |this, _, _, cx| {
                                let next_num = this.layout.workspaces.len() + 1;
                                this.layout.workspaces.push(WorkspaceLayout::default_workspace(
                                    format!("Workspace {next_num}"),
                                ));
                                this.layout.active_workspace = this.layout.workspaces.len() - 1;
                                cx.notify();
                            },
                        )),
                    ),
            )
            .child(
                div()
                    .text_size(font_xs())
                    .text_color(c(TEXT_MUTED))
                    .child("Drag tabs to dock • Drag dividers to resize"),
            )
            .into_any_element()
    }

    fn render_panel_content(
        &mut self,
        panel: PanelId,
        window: &mut Window,
        cx: &mut Context<Self>,
    ) -> AnyElement {
        match panel {
            PanelId::Viewport => self.viewport_panel.update(cx, |vp, cx| {
                vp.render_with_surface(self.shared_surface, window, cx)
                    .into_any_element()
            }),
            PanelId::Hierarchy => {
                let selected_uuid = self.engine.borrow().selected_entity;
                self.hierarchy_panel.update(cx, |hp, cx| {
                    hp.render_panel(&self.hierarchy_cache, selected_uuid, window, cx)
                        .into_any_element()
                })
            }
            PanelId::Inspector(slot) => {
                let selected_uuid = self.engine.borrow().selected_entity;
                let insp = self.ensure_inspector(slot, cx);
                insp.update(cx, |ip, cx| {
                    ip.render_panel(&self.hierarchy_cache, selected_uuid, window, cx)
                        .into_any_element()
                })
            }
            PanelId::ContentBrowser(slot) => {
                let cb = self.ensure_content_browser(slot, cx);
                cb.update(cx, |p, cx| p.render_panel(window, cx).into_any_element())
            }
            PanelId::Console => self
                .console_panel
                .update(cx, |cp, cx| cp.render_panel(window, cx).into_any_element()),
            PanelId::SceneRenderer => self.scene_renderer_panel.update(cx, |sr, cx| {
                sr.render_panel(window, cx).into_any_element()
            }),
            PanelId::GameViewport => self.game_viewport_panel.update(cx, |gv, cx| {
                gv.render_panel(self.game_shared_surface, window, cx)
                    .into_any_element()
            }),
            PanelId::Network => self.network_panel.update(cx, |np, cx| {
                np.render_panel(window, cx).into_any_element()
            }),
            PanelId::AssetRegistry => self.asset_registry_panel.update(cx, |ar, cx| {
                ar.render_panel(window, cx).into_any_element()
            }),
            PanelId::AssetEditor(handle) => {
                if !self.asset_editors.contains_key(&handle) {
                    let _ = self.engine.borrow().asset_editor_open(handle);
                    let eng = self.engine.clone();
                    let ov = self.overlay.clone();
                    let ent = cx.new(|_| AssetEditorPanel::new(handle, eng, ov));
                    self.asset_editors.insert(handle, ent);
                }
                let ent = self.asset_editors.get(&handle).unwrap().clone();
                ent.update(cx, |ae, cx| ae.render_panel(window, cx))
            }
        }
    }

    fn render_dock_node(
        &mut self,
        node: &DockNode,
        path: Vec<usize>,
        window: &mut Window,
        cx: &mut Context<Self>,
    ) -> AnyElement {
        match node {
            DockNode::Split { axis, children } => {
                let is_h = *axis == SplitAxis::Horizontal;
                let total_weight: f32 = children.iter().map(|c| c.weight.max(0.05)).sum();
                let split_map = self.split_bounds.clone();
                let path_bounds = path.clone();

                let mut container = div()
                    .relative()
                    .size_full()
                    .flex()
                    .when(is_h, |d| d.flex_row())
                    .when(!is_h, |d| d.flex_col())
                    .gap(px(2.0))
                    .child(
                        canvas(
                            |_, _, _| {},
                            move |bounds, _, _, _| {
                                split_map.borrow_mut().insert(path_bounds.clone(), bounds);
                            },
                        )
                        .absolute()
                        .inset_0(),
                    );

                for (i, ch) in children.iter().enumerate() {
                    if i > 0 {
                        let s_idx = i - 1;
                        let s_path = path.clone();
                        let s_bounds_map = self.split_bounds.clone();
                        let axis_val = *axis;
                        let splitter = div()
                            .id(("dock-split", path.len() * 100 + i))
                            .when(is_h, |d| {
                                d.w(px(4.0))
                                    .h_full()
                                    .cursor_ew_resize()
                            })
                            .when(!is_h, |d| {
                                d.h(px(4.0))
                                    .w_full()
                                    .cursor_ns_resize()
                            })
                            .rounded(px(2.0))
                            .bg(c(BG))
                            .hover(|s| s.bg(c(BORDER_STRONG)))
                            .on_mouse_down(
                                MouseButton::Left,
                                cx.listener(move |this, ev: &MouseDownEvent, _, cx| {
                                    cx.stop_propagation();
                                    let b = s_bounds_map
                                        .borrow()
                                        .get(&s_path)
                                        .copied()
                                        .unwrap_or_default();
                                    let extent = if is_h {
                                        f32::from(b.size.width).max(200.0)
                                    } else {
                                        f32::from(b.size.height).max(200.0)
                                    };
                                    let start = if is_h {
                                        f32::from(ev.position.x)
                                    } else {
                                        f32::from(ev.position.y)
                                    };
                                    this.active_splitter_drag = Some(ActiveSplitterDrag {
                                        path: s_path.clone(),
                                        splitter_idx: s_idx,
                                        axis: axis_val,
                                        last_pos: start,
                                        container_extent: extent,
                                    });
                                    this.viewport_panel
                                        .update(cx, |vp, _| vp.is_dragging_splitter = true);
                                    cx.notify();
                                }),
                            );
                        container = container.child(splitter);
                    }

                    let mut child_path = path.clone();
                    child_path.push(i);
                    let child_el = self.render_dock_node(&ch.node, child_path, window, cx);
                    let frac = (ch.weight.max(0.05) / total_weight).clamp(0.05, 0.95);

                    let slot = div()
                        .flex_basis(relative(frac))
                        .flex_grow(1.0)
                        .flex_shrink_1()
                        .min_w_0()
                        .min_h_0()
                        .h_full()
                        .w_full()
                        .overflow_hidden()
                        .child(child_el);

                    container = container.child(slot);
                }

                container.into_any_element()
            }
            DockNode::Tabs { id, tabs, active } => {
                let group_id = *id;
                let active_idx = (*active).min(tabs.len().saturating_sub(1));
                let active_panel = tabs.get(active_idx).copied();
                let show_header = tabs.len() > 1
                    || active_panel.is_some_and(|p| p != PanelId::Viewport && p.can_close())
                    || self.active_tab_drag.as_ref().is_some_and(|d| d.dragging);

                let body = active_panel
                    .map(|p| self.render_panel_content(p, window, cx))
                    .unwrap_or_else(|| div().size_full().into_any_element());

                let gb_map = self.group_bounds.clone();
                let drop_preview = self
                    .active_tab_drag
                    .as_ref()
                    .filter(|d| d.dragging)
                    .and_then(|d| d.hover_target)
                    .filter(|(gid, _)| *gid == group_id)
                    .map(|(_, zone)| render_drop_zone_preview(zone));

                div()
                    .relative()
                    .size_full()
                    .rounded(px(RADIUS_MD))
                    .bg(c(PANEL_BG))
                    .border_1()
                    .border_color(c(BORDER_SUBTLE))
                    .overflow_hidden()
                    .flex()
                    .flex_col()
                    .child(
                        canvas(
                            |_, _, _| {},
                            move |bounds, _, _, _| {
                                gb_map.borrow_mut().insert(group_id, bounds);
                            },
                        )
                        .absolute()
                        .inset_0(),
                    )
                    .when(show_header, |d| {
                        d.child(
                            div()
                                .h(px(26.0))
                                .w_full()
                                .px_1()
                                .bg(c(HEADER_BG))
                                .border_b_1()
                                .border_color(c(BORDER_SUBTLE))
                                .flex()
                                .items_center()
                                .gap_1()
                                .children(tabs.iter().enumerate().map(|(t_idx, panel)| {
                                    let panel = *panel;
                                    let is_act = t_idx == active_idx;
                                    let can_close = panel.can_close();

                                    div()
                                        .id(("dock-tab", (group_id * 32 + t_idx as u64) as usize))
                                        .h(px(20.0))
                                        .px_2()
                                        .rounded(px(RADIUS_SM))
                                        .flex()
                                        .items_center()
                                        .gap_1()
                                        .text_size(font_xs())
                                        .cursor_pointer()
                                        .bg(c(if is_act { PANEL_BG } else { HEADER_BG }))
                                        .border_1()
                                        .border_color(c(if is_act {
                                            BORDER
                                        } else {
                                            HEADER_BG
                                        }))
                                        .text_color(c(if is_act { TEXT } else { TEXT_MUTED }))
                                        .hover(|s| {
                                            if is_act {
                                                s
                                            } else {
                                                s.bg(c(BTN_BG)).text_color(c(TEXT_SECONDARY))
                                            }
                                        })
                                        .on_mouse_down(
                                            MouseButton::Left,
                                            cx.listener(move |this, ev: &MouseDownEvent, _, cx| {
                                                cx.stop_propagation();
                                                this.active_workspace_mut()
                                                    .root
                                                    .set_active_tab(group_id, t_idx);
                                                this.active_tab_drag = Some(ActiveTabDrag {
                                                    panel,
                                                    start_pos: ev.position,
                                                    dragging: false,
                                                    hover_target: None,
                                                });
                                                cx.notify();
                                            }),
                                        )
                                        .child(lucide_icon(
                                            panel.icon(),
                                            11.0,
                                            if is_act { TEXT } else { TEXT_MUTED },
                                        ))
                                        .child(match panel {
                                            PanelId::AssetEditor(h) => {
                                                if let Some(ed) = self.asset_editors.get(&h) {
                                                    let p = ed.read(cx);
                                                    if p.last_dirty {
                                                        format!("{} •", p.last_name)
                                                    } else {
                                                        p.last_name.clone()
                                                    }
                                                } else {
                                                    panel.title()
                                                }
                                            }
                                            _ => panel.title(),
                                        })
                                        .when(can_close, |tab_d| {
                                            tab_d.child(
                                                div()
                                                    .id((
                                                        "dock-tab-x",
                                                        (group_id * 32 + t_idx as u64) as usize,
                                                    ))
                                                    .w(px(14.0))
                                                    .h(px(14.0))
                                                    .rounded(px(3.0))
                                                    .flex()
                                                    .items_center()
                                                    .justify_center()
                                                    .hover(|s| s.bg(c(BTN_HOVER)))
                                                    .on_mouse_down(
                                                        MouseButton::Left,
                                                        |_, _, cx| {
                                                            cx.stop_propagation();
                                                        },
                                                    )
                                                    .on_click(cx.listener(
                                                        move |this, _, _, cx| {
                                                            if let PanelId::AssetEditor(h) = panel {
                                                                let dirty = this
                                                                    .asset_editors
                                                                    .get(&h)
                                                                    .is_some_and(|e| e.read(cx).last_dirty);
                                                                if dirty {
                                                                    this.pending_close_asset = Some(h);
                                                                    cx.notify();
                                                                    return;
                                                                }
                                                                this.close_asset_editor_tab(h, false, cx);
                                                                return;
                                                            }
                                                            let ws = this.active_workspace_mut();
                                                            ws.root.remove_panel(panel);
                                                            ws.root.prune();
                                                            cx.notify();
                                                        },
                                                    ))
                                                    .child(lucide_icon(
                                                        Icon::X,
                                                        9.0,
                                                        TEXT_MUTED,
                                                    )),
                                            )
                                        })
                                })),
                        )
                    })
                    .child(div().flex_1().min_h_0().min_w_0().child(body))
                    .when_some(drop_preview, |d, preview| d.child(preview))
                    .into_any_element()
            }
        }
    }
}

impl Focusable for EditorWorkspace {
    fn focus_handle(&self, _cx: &App) -> FocusHandle {
        self.focus_handle.clone()
    }
}

impl Render for EditorWorkspace {
    fn render(&mut self, window: &mut Window, cx: &mut Context<Self>) -> impl IntoElement {
        if !self.closing {
            let weak = cx.entity().downgrade();
            window.on_next_frame(move |window, cx| {
                let _ = weak.update(cx, |this, cx| this.tick_frame(window, cx));
            });
        }
        self.modal_blocking.set(self.is_modal_active());

        let mut open_panels = Vec::new();
        self.active_workspace().root.collect_panels(&mut open_panels);

        let menu_info = {
            let eng = self.engine.borrow();
            MenuBarOverlayContext {
                has_project: eng.project_is_open(),
                can_undo: eng.can_undo(),
                can_redo: eng.can_redo(),
                undo_name: eng.undo_name(),
                redo_name: eng.redo_name(),
                vsync: eng.is_vsync(),
                open_panels,
                nav_mode: eng.nav_mode,
                gizmo_op: eng.gizmo_op,
                snap_enabled: eng.snap_enabled,
            }
        };
        let fps = self.engine.borrow().fps;
        let ws_weak = cx.entity().downgrade();
        let dispatch = Rc::new(move |cmd: MenuCommand, win: &mut Window, cx: &mut App| {
            if let Some(ent) = ws_weak.upgrade() {
                ent.update(cx, |this, cx| {
                    this.execute_command(cmd.clone(), win, cx);
                });
            }
        });

        let menu_bar_el = render_menu_bar_overlay(
            &self.engine,
            &self.overlay,
            &self.menu_trigger_bounds,
            &self.active_top_menu,
            menu_info,
            fps,
            dispatch,
            cx,
        );
        let workspace_strip_el = self.render_workspace_strip(cx);
        let root_node = self.active_workspace().root.clone();
        let dock_el = self.render_dock_node(&root_node, Vec::new(), window, cx);
        let status_bar_el = render_status_bar(
            &self.engine,
            &self.inspector_target,
            count_entities_in_tree(&self.hierarchy_cache),
            window,
            cx,
        );
        let overlay_el = render_overlay_layer(&self.overlay, window.viewport_size(), window, cx);
        let project_settings_el = render_project_settings_modal(
            &self.engine,
            &self.overlay,
            &self.project_settings_state,
            window,
            cx,
        );
        let ws_weak_imp = cx.entity().downgrade();
        let asset_importer_el = render_asset_importer_modal(
            &self.engine,
            &self.asset_importer_state,
            Rc::new(move |cx| {
                if let Some(ws) = ws_weak_imp.upgrade() {
                    ws.update(cx, |this, cx| this.sync_all_content_browsers(cx));
                }
            }),
            window,
            cx,
        );
        let pending_asset_modal = self.pending_close_asset.map(|ah| {
            let asset_name = self
                .asset_editors
                .get(&ah)
                .map(|e| e.read(cx).last_name.clone())
                .unwrap_or_else(|| format!("Asset {ah}"));
            div()
                .id("dirty-asset-close-backdrop")
                .absolute()
                .inset_0()
                .occlude()
                .bg(ca(BACKDROP_DIM))
                .flex()
                .items_center()
                .justify_center()
                .on_mouse_down(MouseButton::Left, |_, _, cx| cx.stop_propagation())
                .on_scroll(|_, _, cx| cx.stop_propagation())
                .child(
                    div()
                        .id("dirty-asset-close-card")
                        .w(px(380.0))
                        .rounded(px(RADIUS_LG))
                        .bg(c(POPOVER_BG))
                        .border_1()
                        .border_color(c(BORDER))
                        .shadow(shadow_modal())
                        .overflow_hidden()
                        .flex()
                        .flex_col()
                        .child(
                            div()
                                .h(px(36.0))
                                .px_3()
                                .bg(c(HEADER_BG))
                                .border_b_1()
                                .border_color(c(BORDER_SUBTLE))
                                .flex()
                                .items_center()
                                .text_size(font_md())
                                .text_color(c(TEXT))
                                .child("Unsaved Asset Changes"),
                        )
                        .child(
                            div()
                                .p_4()
                                .text_size(font_sm())
                                .text_color(c(TEXT_SECONDARY))
                                .child(format!(
                                    "'{asset_name}' has unsaved changes. Save before closing?"
                                )),
                        )
                        .child(
                            div()
                                .h(px(44.0))
                                .px_3()
                                .bg(c(HEADER_BG))
                                .border_t_1()
                                .border_color(c(BORDER_SUBTLE))
                                .flex()
                                .items_center()
                                .justify_end()
                                .gap_2()
                                .child(
                                    ui_button("dirty-close-cancel", "Cancel", ButtonVariant::Ghost, ButtonSize::Sm, None)
                                        .on_click(cx.listener(|this, _, _, cx| {
                                            this.pending_close_asset = None;
                                            cx.notify();
                                        })),
                                )
                                .child(
                                    ui_button("dirty-close-discard", "Discard", ButtonVariant::Destructive, ButtonSize::Sm, None)
                                        .on_click(cx.listener(move |this, _, _, cx| {
                                            this.close_asset_editor_tab(ah, false, cx);
                                        })),
                                )
                                .child(
                                    ui_button("dirty-close-save", "Save & Close", ButtonVariant::Primary, ButtonSize::Sm, None)
                                        .on_click(cx.listener(move |this, _, _, cx| {
                                            this.close_asset_editor_tab(ah, true, cx);
                                        })),
                                ),
                        ),
                )
                .into_any_element()
        });

        div()
            .id("editor-root")
            .track_focus(&self.focus_handle)
            .size_full()
            .flex()
            .flex_col()
            .bg(c(BG))
            .text_color(c(TEXT))
            .font_family(FONT_UI)
            .on_key_down(cx.listener(Self::on_global_key_down))
            .on_key_up(cx.listener(Self::on_global_key_up))
            .on_modifiers_changed(cx.listener(|this, ev: &ModifiersChangedEvent, window, cx| {
                let _ = window;
                let _ = cx;
                let mod_mask = gpui_mods_to_sdl(&ev.modifiers);
                let eng = this.engine.borrow();
                eng.inject_key(0x4000_00E1_u32 as i32, ev.modifiers.shift, mod_mask, false);
                eng.inject_key(0x4000_00E0_u32 as i32, ev.modifiers.control, mod_mask, false);
                eng.inject_key(0x4000_00E2_u32 as i32, ev.modifiers.alt, mod_mask, false);
            }))
            .on_mouse_down(
                MouseButton::Left,
                cx.listener(|_this, _, _, cx| {
                    let _ = commit_global_numeric_edit(cx);
                }),
            )
            .on_mouse_move(cx.listener(|this, ev: &MouseMoveEvent, _, cx| {
                if handle_global_numeric_mouse_move(ev.position, cx) {
                    return;
                }
                if handle_global_scrollbar_mouse_move(ev.position, cx) {
                    return;
                }
                // 1. Forward numeric scrubbing to InspectorPanel instances
                let insp_list: Vec<_> = this.inspectors.values().cloned().collect();
                for insp in insp_list {
                    insp.update(cx, |ip, cx| ip.handle_root_mouse_move(ev.position, cx));
                }

                // 2. Drive active dock splitter drag
                if let Some(drag) = this.active_splitter_drag.as_mut() {
                    let cur = if drag.axis == SplitAxis::Horizontal {
                        f32::from(ev.position.x)
                    } else {
                        f32::from(ev.position.y)
                    };
                    let delta_px = cur - drag.last_pos;
                    drag.last_pos = cur;
                    let delta_w = delta_px / drag.container_extent;
                    if delta_w.abs() > 0.0005 {
                        let path = drag.path.clone();
                        let s_idx = drag.splitter_idx;
                        this.active_workspace_mut()
                            .root
                            .adjust_split(&path, s_idx, delta_w);
                        cx.notify();
                    }
                }

                // 3. Drive active dock tab drag
                if let Some(mut tdrag) = this.active_tab_drag.take() {
                    let dx = f32::from(ev.position.x - tdrag.start_pos.x);
                    let dy = f32::from(ev.position.y - tdrag.start_pos.y);
                    if !tdrag.dragging && (dx * dx + dy * dy) > 36.0 {
                        tdrag.dragging = true;
                    }
                    if tdrag.dragging {
                        let hover = find_dock_hover(&this.group_bounds.borrow(), ev.position);
                        tdrag.hover_target = hover;
                        this.overlay.borrow_mut().drag_ghost = Some(DragGhostState {
                            position: ev.position,
                            icon: tdrag.panel.icon(),
                            label: tdrag.panel.title(),
                            count: 1,
                            asset_path: None,
                        });
                        this.active_tab_drag = Some(tdrag);
                        cx.notify();
                    } else {
                        this.active_tab_drag = Some(tdrag);
                    }
                }
                if let Some(ghost) = this.overlay.borrow_mut().drag_ghost.as_mut() {
                    if ghost.asset_path.is_some() {
                        ghost.position = ev.position;
                    }
                }
            }))
            .on_mouse_up(
                MouseButton::Left,
                cx.listener(|this, _, window, cx| {
                    let _ = handle_global_numeric_mouse_up(window, cx);
                    let _ = handle_global_scrollbar_mouse_up(cx);
                    {
                        let mut ov = this.overlay.borrow_mut();
                        if ov.drag_ghost.as_ref().is_some_and(|g| g.asset_path.is_some()) {
                            ov.drag_ghost = None;
                        }
                    }
                    let insp_list: Vec<_> = this.inspectors.values().cloned().collect();
                    for insp in insp_list {
                        insp.update(cx, |ip, cx| {
                            ip.handle_root_mouse_up(window, cx);
                        });
                    }

                    if this.active_splitter_drag.take().is_some() {
                        this.viewport_panel
                            .update(cx, |vp, _| vp.is_dragging_splitter = false);
                        cx.notify();
                    }

                    if let Some(tdrag) = this.active_tab_drag.take() {
                        this.overlay.borrow_mut().drag_ghost = None;
                        if tdrag.dragging {
                            if let Some((target_gid, zone)) = tdrag.hover_target {
                                let panel = tdrag.panel;
                                let ws = this.active_workspace_mut();
                                let mut next_gid = ws.root.max_group_id() + 1;
                                ws.root.move_panel_to(panel, target_gid, zone, &mut next_gid);
                                ws.root.prune();
                            }
                        }
                        cx.notify();
                    }
                }),
            )
            .child(menu_bar_el)
            .child(workspace_strip_el)
            .child(div().flex_1().min_h_0().p_1().child(dock_el))
            .child(status_bar_el)
            .when_some(project_settings_el, |this, el| this.child(el))
            .when_some(asset_importer_el, |this, el| this.child(el))
            .when_some(pending_asset_modal, |this, el| this.child(el))
            .when_some(overlay_el, |this, el| this.child(el))
    }
}

fn find_dock_hover(
    groups: &HashMap<u64, Bounds<Pixels>>,
    pos: Point<Pixels>,
) -> Option<(u64, DockDropZone)> {
    for (&gid, bounds) in groups {
        if bounds.contains(&pos) {
            let w = f32::from(bounds.size.width).max(1.0);
            let h = f32::from(bounds.size.height).max(1.0);
            let nx = f32::from(pos.x - bounds.origin.x) / w;
            let ny = f32::from(pos.y - bounds.origin.y) / h;

            let zone = if nx < 0.22 {
                DockDropZone::Left
            } else if nx > 0.78 {
                DockDropZone::Right
            } else if ny < 0.22 {
                DockDropZone::Top
            } else if ny > 0.78 {
                DockDropZone::Bottom
            } else {
                DockDropZone::Center
            };
            return Some((gid, zone));
        }
    }
    None
}

fn render_drop_zone_preview(zone: DockDropZone) -> AnyElement {
    let base = div()
        .absolute()
        .rounded(px(RADIUS_MD))
        .bg(ca(DROP_HIGHLIGHT))
        .border_2()
        .border_color(c(DROP_LINE));

    match zone {
        DockDropZone::Left => base.top_1().bottom_1().left_1().w(relative(0.45)),
        DockDropZone::Right => base.top_1().bottom_1().right_1().w(relative(0.45)),
        DockDropZone::Top => base.top_1().left_1().right_1().h(relative(0.45)),
        DockDropZone::Bottom => base.bottom_1().left_1().right_1().h(relative(0.45)),
        DockDropZone::Center => base.inset_1(),
    }
    .into_any_element()
}
