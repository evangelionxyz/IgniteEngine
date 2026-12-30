//! Main editor workspace composition, panel docking, and editor event routing.

use std::cell::{Cell, RefCell};
use std::collections::HashMap;
use std::path::PathBuf;
use std::rc::Rc;
use std::time::{Duration, Instant};

use gpui::{
    AnyElement, App, Bounds, Context, Entity, EntityId, FocusHandle, Focusable, IntoElement,
    KeyDownEvent, KeyUpEvent, ModifiersChangedEvent, MouseButton, MouseDownEvent, MouseMoveEvent,
    ParentElement, PathPromptOptions, Pixels, Point, Render, StyleRefinement, Styled, Window,
    WindowBounds, WindowHandle, WindowKind, WindowOptions, WindowsSharedSurface, canvas, div,
    prelude::*, px, relative, size,
};

use crate::engine::{
    ADDABLE_COMPONENTS, EngineBridge, HierarchyNodeJson, SceneState, count_entities_in_tree,
    fixed_c_buf_to_string, get_or_init_engine,
};
use crate::floating_window::FloatingPanelWindow;
use crate::layout_persistence::{
    EditorWindowsState, load_and_apply_editor_states, load_editor_layout, save_editor_layout,
    save_editor_states,
};
use crate::panels::asset_editors::AssetEditorPanel;
use crate::panels::asset_importer::{AssetImporterState, render_asset_importer_modal};
use crate::panels::asset_registry::AssetRegistryPanel;
use crate::panels::code_editor::CodeEditorPanel;
use crate::panels::console::ConsolePanel;
use crate::panels::content_browser::ContentBrowserPanel;
use crate::panels::export_panel::ExportPanel;
use crate::panels::game_viewport::GameViewportPanel;
use crate::panels::hierarchy::HierarchyPanel;
use crate::panels::inspector::{InspectorPanel, InspectorTarget};
use crate::panels::menu_bar::{
    MenuBarOverlayContext, MenuCommand, MenuTriggerBounds, TopMenu, new_menu_trigger_bounds,
    render_menu_bar_overlay,
};
use crate::panels::network_panel::NetworkPanel;
use crate::panels::project_hub::ProjectHubPanel;
use crate::panels::project_settings::{ProjectSettingsState, render_project_settings_modal};
use crate::panels::rmlui_studio::{RmlUiStudioPanel, UiInspectorPanel, UiStudioSharedState};
use crate::panels::scene_renderer::SceneRendererPanel;
use crate::panels::status_bar::{STATUS_BAR_H, StatusBarPanel};
use crate::panels::viewport::{ViewportPanel, gpui_key_to_sdl, gpui_mods_to_sdl};
use crate::ui::context_menu::MenuItem;
use crate::ui::controls::{ButtonSize, ButtonVariant, icon_button, ui_button};
use crate::ui::dock::{
    DockDropTarget, DockDropZone, DockNode, DockOrigin, EditorLayoutConfig, PanelId, SplitAxis,
    WorkspaceLayout,
};
use crate::ui::drag_number::{
    commit_global_numeric_edit, handle_global_numeric_mouse_move, handle_global_numeric_mouse_up,
    is_global_numeric_focused,
};
use crate::ui::icons::{Icon, lucide_icon};
use crate::ui::overlay::{
    DragGhostState, EditorViewKind, LoadingNotificationState, OverlayLayerView, OverlayState,
    notify_asset_drag_targets, notify_editor_views, notify_overlay_views, notify_scene_views,
    register_editor_view, unregister_editor_view,
};
use crate::ui::scrollbar::{handle_global_scrollbar_mouse_move, handle_global_scrollbar_mouse_up};
use crate::ui::sidebar_dock::{
    SidebarCallbacks, SidebarEdge, render_empty_sidebar_drop_zone, render_pinned_sidebar,
    render_sidebar_flyout, render_sidebar_strip,
};
use crate::ui::stage::{EditorStage, StageRailSide, render_stage_rail};
use crate::ui::theme::{
    BACKDROP_DIM, BG, BORDER, BORDER_STRONG, BORDER_SUBTLE, BTN_BG, BTN_HOVER, DROP_HIGHLIGHT,
    DROP_LINE, FONT_UI, HEADER_BG, PANEL_BG, POPOVER_BG, RADIUS_LG, RADIUS_MD, RADIUS_SM, TEXT,
    TEXT_MUTED, TEXT_SECONDARY, c, ca, font_md, font_sm, font_xs, shadow_modal,
};
use crate::ui::tooltip::TooltipExt;

fn cached_full_view<V: Render + 'static>(entity: &Entity<V>) -> AnyElement {
    entity
        .clone()
        .cached(StyleRefinement::default().size_full())
        .into_any_element()
}

fn cached_status_bar_view(entity: &Entity<StatusBarPanel>) -> AnyElement {
    entity
        .clone()
        .cached(StyleRefinement::default().w_full().h(px(STATUS_BAR_H)).flex_shrink_0())
        .into_any_element()
}

fn read_prefab_isolation_tuple(eng: &EngineBridge) -> (bool, String) {
    eng.prefab_isolation()
}

/// Timeline panel wrapper that follows the currently selected animation asset.
pub struct AnimTimelinePanel {
    engine: Rc<RefCell<EngineBridge>>,
    asset_editors: Rc<RefCell<HashMap<u64, Entity<AssetEditorPanel>>>>,
    target_handle: Option<u64>,
}

impl AnimTimelinePanel {
    /// Creates a timeline panel connected to the shared engine bridge.
    pub fn new(
        engine: Rc<RefCell<EngineBridge>>,
        asset_editors: Rc<RefCell<HashMap<u64, Entity<AssetEditorPanel>>>>,
    ) -> Self {
        Self {
            engine,
            asset_editors,
            target_handle: None,
        }
    }

    /// Changes the animation asset whose timeline is displayed.
    pub fn set_target_handle(&mut self, handle: Option<u64>) {
        self.target_handle = handle;
    }

    fn is_timeline_asset_type(&self, handle: u64) -> bool {
        let state = self.engine.borrow().asset_editor_state_json(handle);
        matches!(
            state.get("type").and_then(|v| v.as_str()),
            Some("SkeletalAnimation" | "AnimationMontage")
        )
    }
}

impl Render for AnimTimelinePanel {
    fn render(&mut self, window: &mut Window, cx: &mut Context<Self>) -> impl IntoElement {
        let editors = self.asset_editors.borrow().clone();
        let mut target = self
            .target_handle
            .filter(|h| editors.contains_key(h) && self.is_timeline_asset_type(*h));
        if target.is_none() {
            let mut handles: Vec<u64> = editors.keys().copied().collect();
            handles.sort_unstable();
            for h in handles {
                if self.is_timeline_asset_type(h) {
                    target = Some(h);
                    self.target_handle = Some(h);
                    break;
                }
            }
        }
        if let Some(h) = target {
            if let Some(ae) = editors.get(&h) {
                return ae.update(cx, |p, cx| p.render_dedicated_timeline(window, cx));
            }
        }
        div()
            .size_full()
            .bg(c(BG))
            .flex()
            .flex_col()
            .items_center()
            .justify_center()
            .gap_1()
            .p_4()
            .child(
                div()
                    .text_size(font_sm())
                    .text_color(c(TEXT_SECONDARY))
                    .child("Animation Timeline"),
            )
            .child(
                div()
                    .text_size(font_xs())
                    .text_color(c(TEXT_MUTED))
                    .child("Open a Skeletal Animation or Animation Montage asset to view and edit tracks & notifies."),
            )
            .into_any_element()
    }
}

#[derive(Clone, Copy, Debug, PartialEq, Eq, Hash)]
enum DockTreeOwner {
    Center,
    Sidebar(SidebarEdge),
}

impl DockTreeOwner {
    fn seed(self) -> usize {
        match self {
            DockTreeOwner::Center => 0,
            DockTreeOwner::Sidebar(SidebarEdge::Left) => 1,
            DockTreeOwner::Sidebar(SidebarEdge::Right) => 2,
            DockTreeOwner::Sidebar(SidebarEdge::Bottom) => 3,
        }
    }
}

#[derive(Clone, Debug)]
struct ActiveSplitterDrag {
    owner: DockTreeOwner,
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
    hover_target: Option<DockDropTarget>,
}

#[derive(Clone, Copy, Debug, Default, PartialEq, Eq)]
enum ActiveViewportFocus {
    #[default]
    None,
    Editor,
    Game,
}

/// Root GPUI view coordinating editor panels, layout, and engine state.
pub struct EditorWorkspace {
    entity_id: EntityId,
    engine: Rc<RefCell<EngineBridge>>,
    overlay: Rc<RefCell<OverlayState>>,
    overlay_layer: Entity<OverlayLayerView>,
    has_floating_windows: Rc<Cell<bool>>,
    active_vp_focus: Rc<Cell<ActiveViewportFocus>>,
    inspector_target: Rc<RefCell<InspectorTarget>>,
    asset_details_path: Rc<RefCell<Option<PathBuf>>>,
    hierarchy_panel: Entity<HierarchyPanel>,
    viewport_panel: Entity<ViewportPanel>,
    game_viewport_panel: Entity<GameViewportPanel>,
    scene_renderer_panel: Entity<SceneRendererPanel>,
    asset_registry_panel: Entity<AssetRegistryPanel>,
    network_panel: Entity<NetworkPanel>,
    console_panel: Entity<ConsolePanel>,
    status_bar_panel: Entity<StatusBarPanel>,
    anim_timeline_panel: Entity<AnimTimelinePanel>,
    export_panel: Entity<ExportPanel>,
    project_hub_panel: Entity<ProjectHubPanel>,
    code_editor_panel: Entity<CodeEditorPanel>,
    rmlui_studio_panel: Entity<RmlUiStudioPanel>,
    ui_inspector_panel: Entity<UiInspectorPanel>,
    last_ui_studio_hash: u64,
    pending_ui_studio_sync_at: Option<Instant>,
    last_scene_state: SceneState,
    project_settings_state: Rc<RefCell<ProjectSettingsState>>,
    asset_importer_state: Rc<RefCell<AssetImporterState>>,
    batch_editor_state: Rc<RefCell<crate::panels::asset_editors::batch_asset_editor::BatchAssetEditorState>>,
    inspectors: HashMap<u8, Entity<InspectorPanel>>,
    content_browsers: HashMap<u8, Entity<ContentBrowserPanel>>,
    asset_editors: Rc<RefCell<HashMap<u64, Entity<AssetEditorPanel>>>>,
    pending_close_asset: Option<u64>,
    active_project_op_in_flight: bool,
    active_project_op_revision: u64,
    active_project_op_name: String,
    active_project_op_path: String,
    shared_surface: Option<WindowsSharedSurface>,
    game_shared_surface: Option<WindowsSharedSurface>,
    modal_blocking: Rc<Cell<bool>>,
    hierarchy_cache: Rc<RefCell<Vec<HierarchyNodeJson>>>,
    last_scene_revision: u64,
    last_logs_revision: u64,
    last_overlay_revision: u64,
    last_anim_timeline_handle: Option<u64>,
    last_tick: Instant,
    last_status_poll: Instant,
    last_play_sync: Instant,
    last_stats_poll: Instant,
    last_thumb_poll: Instant,
    last_anim_timeline_poll: Instant,
    next_frame_scheduled: bool,
    cached_prefab_isolation: (bool, String),
    last_toolbar_state: (i32, i32, bool, bool, bool),
    last_engine_busy: bool,
    last_gi_baking: bool,
    focus_handle: FocusHandle,
    layout: EditorLayoutConfig,
    menu_trigger_bounds: MenuTriggerBounds,
    active_top_menu: Rc<RefCell<Option<TopMenu>>>,
    split_bounds: Rc<RefCell<HashMap<(DockTreeOwner, Vec<usize>), Bounds<Pixels>>>>,
    group_bounds: Rc<RefCell<HashMap<u64, Bounds<Pixels>>>>,
    sidebar_bounds: Rc<RefCell<HashMap<SidebarEdge, Bounds<Pixels>>>>,
    dock_root_bounds: Rc<RefCell<Bounds<Pixels>>>,
    active_splitter_drag: Option<ActiveSplitterDrag>,
    active_sidebar_resize: Option<(SidebarEdge, f32)>,
    active_tab_drag: Option<ActiveTabDrag>,
    floating_windows: HashMap<PanelId, WindowHandle<FloatingPanelWindow>>,
    last_dock_origins: HashMap<PanelId, DockOrigin>,
    last_sidebar_origins: HashMap<PanelId, SidebarEdge>,
    pending_redock: Rc<RefCell<Vec<PanelId>>>,
    pending_float_closed: Rc<RefCell<Vec<PanelId>>>,
    closing: bool,
    force_closing: bool,
    last_project_dir: Option<String>,
}

impl EditorWorkspace {
    /// Constructs the editor workspace and optionally opens a startup project.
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
        let has_floating_windows = Rc::new(Cell::new(false));
        let overlay_layer = cx.new({
            let ov = overlay.clone();
            let hf = has_floating_windows.clone();
            move |cx| OverlayLayerView::new(ov, true, hf, cx)
        });
        let entity_id = cx.entity_id();
        register_editor_view(EditorViewKind::Workspace, entity_id);
        let inspector_target = Rc::new(RefCell::new(InspectorTarget::None));
        let asset_details_path = Rc::new(RefCell::new(None));
        let modal_blocking = Rc::new(Cell::new(false));

        let hierarchy_cache = Rc::new(RefCell::new(engine.borrow().scene_hierarchy()));
        let asset_editors = Rc::new(RefCell::new(HashMap::new()));
        let hierarchy_panel = cx.new(|_| {
            let mut h = HierarchyPanel::new(engine.clone(), inspector_target.clone());
            h.set_overlay(overlay.clone());
            h.set_hierarchy_cache(hierarchy_cache.clone());
            h
        });
        let active_vp_focus = Rc::new(Cell::new(ActiveViewportFocus::None));
        let vp_focus_for_editor = active_vp_focus.clone();
        let viewport_panel = cx.new(|cx| {
            let mut v = ViewportPanel::new(engine.clone(), inspector_target.clone(), cx);
            v.set_overlay(overlay.clone());
            v.set_modal_blocking(modal_blocking.clone());
            v.set_on_focus_editor(Rc::new(move || {
                vp_focus_for_editor.set(ActiveViewportFocus::Editor);
            }));
            v
        });
        let console_panel = cx.new(|_| {
            let mut con = ConsolePanel::new(engine.clone());
            con.set_overlay(overlay.clone());
            con
        });
        let vp_focus_for_game = active_vp_focus.clone();
        let eng_for_game_focus = engine.clone();
        let game_viewport_panel = cx.new(|cx| {
            let mut gv = GameViewportPanel::new(engine.clone(), cx);
            gv.set_overlay(overlay.clone());
            gv.set_on_focus_game(Rc::new(move |_, _| {
                vp_focus_for_game.set(ActiveViewportFocus::Game);
                let eng = eng_for_game_focus.borrow();
                eng.input_set_cursor_force_unlocked(false);
                if eng.scene_state() != SceneState::Edit {
                    eng.set_gameplay_input_enabled(true);
                }
            }));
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
        let batch_editor_state = Rc::new(RefCell::new(
            crate::panels::asset_editors::batch_asset_editor::BatchAssetEditorState::default(),
        ));

        let mut inspectors = HashMap::new();
        let ws_weak_i0 = cx.entity().downgrade();
        inspectors.insert(
            0,
            cx.new(|_| {
                let mut insp = InspectorPanel::new(engine.clone(), inspector_target.clone());
                insp.set_overlay(overlay.clone());
                insp.set_shared_caches(hierarchy_cache.clone(), asset_editors.clone());
                insp.set_asset_details_path(asset_details_path.clone());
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
                cb.set_asset_details_path(asset_details_path.clone());
                cb.set_importer(asset_importer_state.clone());
                let w = ws_weak_cb0.clone();
                cb.set_on_open_asset(Rc::new(move |handle, _win, cx| {
                    if let Some(ws) = w.upgrade() {
                        ws.update(cx, |this, cx| this.open_asset_editor(handle, cx));
                    }
                }));
                let ws_scr = ws_weak_cb0.clone();
                cb.set_on_open_script(Rc::new(move |path, _win, cx| {
                    if let Some(ws) = ws_scr.upgrade() {
                        ws.update(cx, |this, cx| this.open_script_file(path, cx));
                    }
                }));
                let ws_bat = ws_weak_cb0.clone();
                cb.set_on_open_batch_edit(Rc::new(move |paths, win, cx| {
                    if let Some(ws) = ws_bat.upgrade() {
                        ws.update(cx, |this, cx| this.open_batch_asset_editor(paths, win, cx));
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

        let (initial_revision, entity_count, cached_prefab_isolation, last_toolbar_state) = {
            let eng = engine.borrow();
            let tree = hierarchy_cache.borrow();
            (
                eng.scene_revision(),
                count_entities_in_tree(&tree),
                read_prefab_isolation_tuple(&eng),
                (
                    eng.nav_mode,
                    eng.gizmo_op,
                    eng.snap_enabled,
                    eng.can_undo(),
                    eng.can_redo(),
                ),
            )
        };
        let status_bar_panel = cx.new(|_| {
            let mut sb = StatusBarPanel::new(engine.clone(), inspector_target.clone(), entity_count);
            sb.set_overlay(overlay.clone());
            sb
        });
        let anim_timeline_panel =
            cx.new(|_| AnimTimelinePanel::new(engine.clone(), asset_editors.clone()));
        let export_panel = cx.new(|_| ExportPanel::new(engine.clone()));
        let ws_weak_ph_create = cx.entity().downgrade();
        let ws_weak_ph_open = cx.entity().downgrade();
        let ws_weak_ph_dlg = cx.entity().downgrade();
        let project_hub_panel = cx.new(|_| {
            let mut ph = ProjectHubPanel::new();
            ph.set_callbacks(
                Rc::new(move |name, parent, win, cx| {
                    let _ = ws_weak_ph_create.update(cx, |this, cx| {
                        this.guard_unsaved_changes(
                            "Create New Project",
                            "There are unsaved changes in the current project. Save before creating a new project?",
                            {
                                let n = name.clone();
                                let p = parent.clone();
                                move |this, win, cx| {
                                    this.create_project_now(&n, &p, win, cx);
                                }
                            },
                            win,
                            cx,
                        );
                    });
                }),
                Rc::new(move |path, win, cx| {
                    let _ = ws_weak_ph_open.update(cx, |this, cx| {
                        this.guard_unsaved_changes(
                            "Open Project",
                            "There are unsaved changes in the current project. Save before switching projects?",
                            {
                                let p = path.clone();
                                move |this, win, cx| {
                                    this.open_project_now(&p, win, cx);
                                }
                            },
                            win,
                            cx,
                        );
                    });
                }),
                Rc::new(move |win, cx| {
                    let _ = ws_weak_ph_dlg.update(cx, |this, cx| {
                        this.execute_command(MenuCommand::OpenProject, win, cx);
                    });
                }),
            );
            ph
        });
        let eng_ce = engine.clone();
        let ws_weak_ce = cx.entity().downgrade();
        let code_editor_panel = cx.new(|cx| {
            let mut ce = CodeEditorPanel::new(eng_ce, cx);
            let w = ws_weak_ce.clone();
            ce.set_on_open_ui_studio(Rc::new(move |_, cx| {
                if let Some(ws) = w.upgrade() {
                    ws.update(cx, |this, cx| this.open_ui_studio(cx));
                }
            }));
            ce
        });
        let eng_uist = engine.clone();
        let eng_ui_insp = engine.clone();
        let ov_uist = overlay.clone();
        let ui_studio_shared = Rc::new(RefCell::new(UiStudioSharedState::default()));
        let ui_studio_shared_insp = ui_studio_shared.clone();
        let rmlui_studio_panel = cx.new(|cx| {
            let mut st = RmlUiStudioPanel::new(eng_uist, ui_studio_shared, cx);
            st.set_overlay(ov_uist);
            st
        });
        let ui_inspector_panel = cx.new(|cx| UiInspectorPanel::new(eng_ui_insp, ui_studio_shared_insp, cx));
        rmlui_studio_panel.update(cx, |st, _| {
            st.set_inspector_entity(ui_inspector_panel.downgrade());
        });
        ui_inspector_panel.update(cx, |insp, _| {
            insp.set_studio_entity(rmlui_studio_panel.downgrade());
        });
        {
            let ce_save_ref = code_editor_panel.downgrade();
            let ce_disc_ref = code_editor_panel.downgrade();
            status_bar_panel.update(cx, |sb, _| {
                sb.set_code_unsaved_callbacks(
                    Rc::new(move |path, cx| {
                        let _ = ce_save_ref.update(cx, |ce, cx| ce.save_tab_by_path(&path, cx));
                    }),
                    Rc::new(move |path, cx| {
                        let _ = ce_disc_ref.update(cx, |ce, cx| {
                            ce.discard_tab_by_path(&path);
                            cx.notify();
                        });
                    }),
                );
            });
        }
        // Auto-open Project Hub when launched with no active project.
        if !engine.borrow().project_is_open() {
            if let Some(ws) = layout.workspaces.get_mut(layout.active_workspace) {
                ws.sidebars.left.activate_panel(PanelId::ProjectHub);
            }
        } else if let (Some(name), Some(dir)) = (
            engine.borrow().project_name(),
            engine.borrow().project_directory(),
        ) {
            let ixproj = format!("{}/{name}.ixproj", dir.replace('\\', "/"));
            project_hub_panel.update(cx, |ph, cx| {
                ph.record_recent_project(&name, &ixproj, cx);
            });
        }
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
            let mut allow_close = true;
            let mut floats = Vec::new();
            if let Some(ws) = ws_weak.upgrade() {
                ws.update(cx, |this, cx| {
                    if !this.force_closing {
                        let mut dirty = this.engine.borrow().dirty_assets_list();
                        dirty.extend(this.code_editor_panel.read(cx).dirty_unsaved_items());
                        if !dirty.is_empty() {
                            allow_close = false;
                            let ws_save = cx.entity().downgrade();
                            let ws_disc = cx.entity().downgrade();
                            let modal = crate::ui::modal::ModalState::unsaved_changes(
                                "Unsaved Changes",
                                "Save your changes before exiting Ignite Editor?",
                                dirty,
                                move |win, cx| {
                                    let _ = ws_save.update(cx, |this, cx| {
                                        this.save_all_dirty(cx);
                                        this.persist_all_state(Some(win));
                                        this.force_closing = true;
                                        this.closing = true;
                                        for (_, wh) in this.floating_windows.drain() {
                                            let _ = wh.update(cx, |_, fw, _| fw.remove_window());
                                        }
                                        win.remove_window();
                                        cx.quit();
                                    });
                                },
                                move |win, cx| {
                                    let _ = ws_disc.update(cx, |this, cx| {
                                        this.persist_all_state(Some(win));
                                        this.force_closing = true;
                                        this.closing = true;
                                        for (_, wh) in this.floating_windows.drain() {
                                            let _ = wh.update(cx, |_, fw, _| fw.remove_window());
                                        }
                                        win.remove_window();
                                        cx.quit();
                                    });
                                },
                            );
                            this.overlay.borrow_mut().open_modal(modal);
                            notify_overlay_views(cx);
                            return;
                        }
                    }
                    this.persist_all_state(Some(win));
                    this.closing = true;
                    floats.extend(this.floating_windows.drain().map(|(_, h)| h));
                });
            }
            if !allow_close {
                return false;
            }
            for fh in floats {
                let _ = fh.update(cx, |_, fw, _| fw.remove_window());
            }
            // Post WM_QUIT explicitly so GPUI's Windows GetMessageW loop exits cleanly.
            cx.quit();
            true
        });

        gpui_platform::set_vsync_enabled(engine.borrow().is_vsync());
        let now = Instant::now();
        Self {
            entity_id,
            engine,
            overlay,
            overlay_layer,
            has_floating_windows,
            active_vp_focus,
            inspector_target,
            asset_details_path,
            hierarchy_panel,
            viewport_panel,
            game_viewport_panel,
            scene_renderer_panel,
            asset_registry_panel,
            network_panel,
            console_panel,
            status_bar_panel,
            anim_timeline_panel,
            export_panel,
            project_hub_panel,
            code_editor_panel,
            rmlui_studio_panel,
            ui_inspector_panel,
            last_ui_studio_hash: 0,
            pending_ui_studio_sync_at: None,
            last_scene_state: SceneState::Edit,
            project_settings_state,
            asset_importer_state,
            batch_editor_state,
            inspectors,
            content_browsers,
            asset_editors,
            pending_close_asset: None,
            active_project_op_in_flight: false,
            active_project_op_revision: 0,
            active_project_op_name: String::new(),
            active_project_op_path: String::new(),
            shared_surface: None,
            game_shared_surface: None,
            modal_blocking,
            hierarchy_cache,
            last_scene_revision: initial_revision,
            last_logs_revision: 0,
            last_overlay_revision: 0,
            last_anim_timeline_handle: None,
            last_tick: now,
            last_status_poll: now,
            last_play_sync: now,
            last_stats_poll: now,
            last_thumb_poll: now,
            last_anim_timeline_poll: now,
            next_frame_scheduled: false,
            cached_prefab_isolation,
            last_toolbar_state,
            last_engine_busy: false,
            last_gi_baking: false,
            focus_handle,
            layout,
            menu_trigger_bounds: new_menu_trigger_bounds(),
            active_top_menu: Rc::new(RefCell::new(None)),
            split_bounds: Rc::new(RefCell::new(HashMap::new())),
            group_bounds: Rc::new(RefCell::new(HashMap::new())),
            sidebar_bounds: Rc::new(RefCell::new(HashMap::new())),
            dock_root_bounds: Rc::new(RefCell::new(Bounds::default())),
            active_splitter_drag: None,
            active_sidebar_resize: None,
            active_tab_drag: None,
            floating_windows: HashMap::new(),
            last_dock_origins: HashMap::new(),
            last_sidebar_origins: HashMap::new(),
            pending_redock: Rc::new(RefCell::new(Vec::new())),
            pending_float_closed: Rc::new(RefCell::new(Vec::new())),
            closing: false,
            force_closing: false,
            last_project_dir: project_dir,
        }
    }

    fn sanitize_layout(layout: &mut EditorLayoutConfig) {
        if layout.version < 2 {
            // Migrate legacy v1 layouts (which embedded Hierarchy/Inspector/CB/Console in root)
            // to the multi-stage + sidebar shell cleanly.
            *layout = EditorLayoutConfig::default();
            return;
        }
        if layout.version == 2 {
            // Migrate v2 -> v3: Material, VFX, Scripting, and Animation stages now hide
            // Scene Hierarchy and Editor Viewport so each stage focuses on its dedicated tools.
            for stage in [
                EditorStage::Material,
                EditorStage::Vfx,
                EditorStage::Scripting,
                EditorStage::Animation,
            ] {
                let fresh = WorkspaceLayout::for_stage(stage);
                layout.stage_layouts.insert(stage, fresh.clone());
                if layout.active_stage == stage {
                    if let Some(ws) = layout.workspaces.get_mut(layout.active_workspace) {
                        *ws = fresh;
                    }
                }
            }
            layout.version = 3;
        }
        if layout.workspaces.is_empty() {
            layout
                .workspaces
                .push(WorkspaceLayout::for_stage(layout.active_stage));
        }
        if layout.active_workspace >= layout.workspaces.len() {
            layout.active_workspace = layout.workspaces.len() - 1;
        }
        for ws in &mut layout.workspaces {
            ws.root.prune();
            ws.ensure_unique_group_ids();
        }
        for ws in layout.stage_layouts.values_mut() {
            ws.root.prune();
            ws.ensure_unique_group_ids();
        }
    }

    /// Switches to a Blender-style editor stage, preserving the outgoing stage's layout.
    pub fn switch_stage(&mut self, stage: EditorStage, cx: &mut Context<Self>) {
        if self.layout.active_stage == stage {
            return;
        }
        let prev_stage = self.layout.active_stage;
        let mut outgoing = self.active_workspace().clone();
        outgoing.sidebars.close_all_flyouts();
        self.layout.stage_layouts.insert(prev_stage, outgoing);

        let next_ws = self
            .layout
            .stage_layouts
            .get(&stage)
            .cloned()
            .unwrap_or_else(|| WorkspaceLayout::for_stage(stage));
        *self.active_workspace_mut() = next_ws;
        self.layout.active_stage = stage;
        cx.notify();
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
            insp.set_shared_caches(self.hierarchy_cache.clone(), self.asset_editors.clone());
            insp.set_asset_details_path(self.asset_details_path.clone());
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
            cb.set_asset_details_path(self.asset_details_path.clone());
            cb.set_importer(self.asset_importer_state.clone());
            let w = ws_weak.clone();
            cb.set_on_open_asset(Rc::new(move |handle, _win, cx| {
                if let Some(ws) = w.upgrade() {
                    ws.update(cx, |this, cx| this.open_asset_editor(handle, cx));
                }
            }));
            let ws_scr = ws_weak.clone();
            cb.set_on_open_script(Rc::new(move |path, _win, cx| {
                if let Some(ws) = ws_scr.upgrade() {
                    ws.update(cx, |this, cx| this.open_script_file(path, cx));
                }
            }));
            let ws_bat = ws_weak.clone();
            cb.set_on_open_batch_edit(Rc::new(move |paths, win, cx| {
                if let Some(ws) = ws_bat.upgrade() {
                    ws.update(cx, |this, cx| this.open_batch_asset_editor(paths, win, cx));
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
            cb.update(cx, |p, cx| {
                p.sync_project_root();
                cx.notify();
            });
        }
    }

    fn rescan_all_content_browsers(&self, cx: &mut Context<Self>) {
        for cb in self.content_browsers.values() {
            cb.update(cx, |p, cx| {
                p.sync_project_root();
                p.rescan();
                cx.notify();
            });
        }
    }

    fn save_scene_or_prompt_as(&mut self, window: &mut Window, cx: &mut Context<Self>) {
        let (in_prefab_iso, is_saved, has_path, has_project) = {
            let eng = self.engine.borrow();
            (
                eng.prefab_isolation().0,
                eng.scene_is_saved(),
                eng.scene_filepath().is_some(),
                eng.project_is_open(),
            )
        };
        if in_prefab_iso {
            self.engine.borrow().scene_save();
            return;
        }
        if has_project && (!is_saved || !has_path) {
            self.execute_command(MenuCommand::SaveSceneAs, window, cx);
            return;
        }
        if !self.engine.borrow().scene_save() && has_project {
            self.execute_command(MenuCommand::SaveSceneAs, window, cx);
        }
    }

    fn current_windows_state(&self) -> EditorWindowsState {
        let mut open = Vec::new();
        let ws = self.active_workspace();
        ws.root.collect_panels(&mut open);
        ws.sidebars.collect_panels(&mut open);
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

    /// Opens an asset in its matching editor tab, focusing an existing tab if possible.
    pub fn open_asset_editor(&mut self, handle: u64, cx: &mut Context<Self>) {
        if handle == 0 {
            return;
        }
        let asset_info = self.engine.borrow().asset_info_by_handle(handle);
        if let Some((ref path_or_name, ref typ)) = asset_info {
            if typ.eq_ignore_ascii_case("Prefab")
                || path_or_name.to_ascii_lowercase().ends_with(".ixprefab")
            {
                if self.engine.borrow_mut().prefab_enter_isolation(handle) {
                    *self.hierarchy_cache.borrow_mut() = self.engine.borrow().scene_hierarchy();
                    self.cached_prefab_isolation =
                        read_prefab_isolation_tuple(&self.engine.borrow());
                    *self.inspector_target.borrow_mut() = InspectorTarget::None;
                    if let Some(id) = self.inspector_panel_id() {
                        self.active_workspace_mut().root.focus_panel(id);
                    }
                    cx.notify();
                } else {
                    log::warn!("Failed to enter Prefab Isolation Mode for handle {handle}");
                }
                return;
            }
        }
        // Double-click on scripts or RmlUI markup/stylesheets opens the dedicated Code Editor
        // inside the Scripting stage without hijacking the Inspector with raw source code.
        if let Some((ref rel_or_name, ref typ)) = asset_info {
            let lower = rel_or_name.to_ascii_lowercase();
            if typ.eq_ignore_ascii_case("CSharpScript")
                || typ.eq_ignore_ascii_case("LuaScript")
                || typ.eq_ignore_ascii_case("RmlDocument")
                || typ.eq_ignore_ascii_case("RmlStyleSheet")
                || lower.ends_with(".cs")
                || lower.ends_with(".lua")
                || lower.ends_with(".rml")
                || lower.ends_with(".rcss")
                || lower.ends_with(".html")
                || lower.ends_with(".htm")
                || lower.ends_with(".css")
            {
                let abs = self
                    .engine
                    .borrow()
                    .project_asset_abs_path(handle)
                    .unwrap_or_else(|| PathBuf::from(rel_or_name));
                self.open_script_file(abs, cx);
                return;
            }
        }
        if !self.engine.borrow().asset_editor_open(handle) {
            log::warn!("Failed to open asset editor for handle {handle}");
            return;
        }
        // Route asset double-clicks into their dedicated Blender-style stage.
        if let Some((_, ref typ)) = asset_info {
            if let Some(target_stage) = EditorStage::stage_for_asset_type(typ) {
                self.switch_stage(target_stage, cx);
            }
        }
        if !self.asset_editors.borrow().contains_key(&handle) {
            let eng = self.engine.clone();
            let ov = self.overlay.clone();
            let tgt = self.inspector_target.clone();
            let ws_weak_ae = cx.entity().downgrade();
            let ent = cx.new(|_| {
                let mut p = AssetEditorPanel::new(handle, eng, ov);
                p.set_inspector_target(tgt);
                let ws_weak_ae_studio = ws_weak_ae.clone();
                p.on_open_script = Some(Rc::new(move |path, _win, cx| {
                    if let Some(ws) = ws_weak_ae.upgrade() {
                        ws.update(cx, |this, cx| this.open_script_file(path, cx));
                    }
                }));
                p.on_open_ui_studio = Some(Rc::new(move |path, _win, cx| {
                    if let Some(ws) = ws_weak_ae_studio.upgrade() {
                        ws.update(cx, |this, cx| {
                            this.open_script_file(path, cx);
                            this.open_ui_studio(cx);
                        });
                    }
                }));
                p
            });
            self.asset_editors.borrow_mut().insert(handle, ent);
        }
        self.active_workspace_mut()
            .root
            .open_tab_with(PanelId::Viewport, PanelId::AssetEditor(handle));
        *self.inspector_target.borrow_mut() = InspectorTarget::AssetEditor(handle);
        if asset_info
            .as_ref()
            .is_some_and(|(_, t)| t == "SkeletalAnimation" || t == "AnimationMontage")
        {
            self.last_anim_timeline_handle = Some(handle);
            self.anim_timeline_panel.update(cx, |tl, cx| {
                tl.set_target_handle(Some(handle));
                cx.notify();
            });
            // Dock Animation Timeline in the bottom sidebar alongside Content Browser & Console.
            if !self.floating_windows.contains_key(&PanelId::AnimTimeline) {
                self.active_workspace_mut()
                    .sidebars
                    .bottom
                    .activate_panel(PanelId::AnimTimeline);
            }
        }
        cx.notify();
    }

    /// Returns the visible Inspector panel identifier, if one is docked.
    pub(crate) fn inspector_panel_id(&self) -> Option<PanelId> {
        let mut panels = Vec::new();
        let ws = self.active_workspace();
        ws.root.collect_panels(&mut panels);
        ws.sidebars.collect_panels(&mut panels);
        panels
            .into_iter()
            .find(|p| matches!(p, PanelId::Inspector(_)))
            .or_else(|| {
                self.floating_windows
                    .keys()
                    .copied()
                    .find(|p| matches!(p, PanelId::Inspector(_)))
            })
    }

    /// Resolves a panel's current title, including live asset-editor names.
    pub(crate) fn open_batch_asset_editor(
        &mut self,
        paths: Vec<std::path::PathBuf>,
        _window: &mut Window,
        cx: &mut Context<Self>,
    ) {
        self.batch_editor_state
            .borrow_mut()
            .open_snapshot(&paths, &self.engine.borrow());
        if let Some(fh) = self.floating_windows.get(&PanelId::BatchAssetEditor).cloned() {
            let _ = fh.update(cx, |_, win, cx| {
                win.activate_window();
                cx.notify();
            });
            return;
        }
        if let Some(edge) = self
            .active_workspace()
            .sidebars
            .edge_of_panel(PanelId::BatchAssetEditor)
        {
            self.active_workspace_mut()
                .sidebars
                .edge_mut(edge)
                .activate_panel(PanelId::BatchAssetEditor);
        } else {
            self.active_workspace_mut()
                .root
                .open_tab_with(PanelId::Viewport, PanelId::BatchAssetEditor);
        }
        cx.notify();
    }

    pub(crate) fn panel_title_for(&self, panel: PanelId, cx: &App) -> String {
        match panel {
            PanelId::AssetEditor(h) => {
                if let Some(ed) = self.asset_editors.borrow().get(&h) {
                    let p = ed.read(cx);
                    if p.last_dirty {
                        format!("{} *", p.last_name)
                    } else {
                        p.last_name.clone()
                    }
                } else {
                    panel.title()
                }
            }
            _ => panel.title(),
        }
    }

    /// Opens a panel in a detached window while preserving its dock origin.
    pub(crate) fn float_panel(
        &mut self,
        panel: PanelId,
        cursor_in_parent: Option<Point<Pixels>>,
        window: &Window,
        cx: &mut Context<Self>,
    ) {
        if let Some(existing) = self.floating_windows.get(&panel).copied() {
            let _ = existing.update(cx, |_, win, _| win.activate_window());
            return;
        }
        if self.active_workspace().root.panel_count() <= 1
            && self.active_workspace().root.contains_panel(panel)
        {
            return;
        }

        if let Some(edge) = self.active_workspace().sidebars.edge_of_panel(panel) {
            self.last_sidebar_origins.insert(panel, edge);
            self.last_dock_origins.remove(&panel);
        } else if let Some(origin) = self.active_workspace().root.capture_dock_origin(panel) {
            self.last_dock_origins.insert(panel, origin);
            self.last_sidebar_origins.remove(&panel);
        }
        self.active_workspace_mut().sidebars.remove_panel(panel);
        self.active_workspace_mut().root.remove_panel(panel);
        self.active_workspace_mut().root.prune();

        let (default_w, default_h) = match panel {
            PanelId::AssetEditor(_)
            | PanelId::CodeEditor
            | PanelId::GameViewport
            | PanelId::Viewport => (1080.0_f32, 700.0_f32),
            PanelId::ContentBrowser(_) | PanelId::Console => (760.0_f32, 460.0_f32),
            _ => (420.0_f32, 680.0_f32),
        };
        let parent_b = window.bounds();
        let origin = if let Some(p) = cursor_in_parent {
            gpui::point(
                parent_b.origin.x + p.x - px(default_w * 0.25),
                parent_b.origin.y + p.y - px(16.0),
            )
        } else {
            gpui::point(
                parent_b.origin.x + (parent_b.size.width - px(default_w)) * 0.5,
                parent_b.origin.y + (parent_b.size.height - px(default_h)) * 0.5,
            )
        };
        let bounds = Bounds::new(origin, size(px(default_w), px(default_h)));

        let ws_entity = cx.entity().clone();
        let ov = self.overlay.clone();
        let redock = self.pending_redock.clone();
        let closed = self.pending_float_closed.clone();
        let title = panel.title();

        let open_task = cx.open_window(
            WindowOptions {
                window_bounds: Some(WindowBounds::Windowed(bounds)),
                titlebar: Some(gpui::TitlebarOptions {
                    title: Some(title.into()),
                    appears_transparent: true,
                    ..Default::default()
                }),
                kind: WindowKind::Normal,
                ..Default::default()
            },
            move |_, cx| {
                cx.new(|cx| FloatingPanelWindow::new(panel, ws_entity, ov, redock, closed, cx))
            },
        );
        cx.spawn(async move |ws_weak, cx| {
            if let Ok(win_handle) = open_task.await {
                let _ = ws_weak.update(cx, |this, cx| {
                    this.floating_windows.insert(panel, win_handle);
                    cx.notify();
                });
            } else {
                let _ = ws_weak.update(cx, |this, cx| {
                    let ws = this.active_workspace_mut();
                    if !ws.root.contains_panel(panel) {
                        ws.root.add_panel_fallback(panel);
                    }
                    cx.notify();
                });
            }
        })
        .detach();
        cx.notify();
    }

    fn close_asset_editor_tab(&mut self, handle: u64, save: bool, cx: &mut Context<Self>) {
        self.engine.borrow().asset_editor_close(handle, save);
        self.asset_editors.borrow_mut().remove(&handle);
        if let Some(win_handle) = self.floating_windows.remove(&PanelId::AssetEditor(handle)) {
            let _ = win_handle.update(cx, |_, w, _| w.remove_window());
        }
        self.active_workspace_mut()
            .root
            .remove_panel(PanelId::AssetEditor(handle));
        self.active_workspace_mut().root.prune();
        self.pending_close_asset = None;
        if matches!(&*self.inspector_target.borrow(), InspectorTarget::AssetEditor(h) if *h == handle)
        {
            *self.inspector_target.borrow_mut() = InspectorTarget::None;
        }
        cx.notify();
    }

    /// Opens a `.cs` or `.lua` script file inside the single `CodeEditorPanel`
    /// instance, focusing whichever location currently hosts it (floating window,
    /// sidebar dock, or main dock group) instead of spawning a duplicate tab.
    /// Reports whether `panel` is actively visible (floating, active dock tab, split child, or active sidebar flyout).
    pub fn is_panel_visible(&self, panel: PanelId) -> bool {
        if self.floating_windows.contains_key(&panel) {
            return true;
        }
        let ws = self.active_workspace();
        ws.root.is_panel_visible(panel) || ws.sidebars.is_panel_visible(panel)
    }

    /// Opens and focuses the isolated RmlUi Live Studio side-by-side with Code Editor.
    pub fn open_ui_studio(&mut self, cx: &mut Context<Self>) {
        self.engine.borrow().ui_studio_open();
        self.rmlui_studio_panel.read(cx).push_settings();
        if let Some(existing) = self.floating_windows.get(&PanelId::RmlUiStudio).copied() {
            let _ = existing.update(cx, |_, win, _| win.activate_window());
        } else if self.active_workspace().root.contains_panel(PanelId::RmlUiStudio) {
            self.active_workspace_mut()
                .root
                .focus_panel(PanelId::RmlUiStudio);
        } else if let Some(ce_gid) = self
            .active_workspace()
            .root
            .group_id_for_panel(PanelId::CodeEditor)
        {
            if !self.active_workspace_mut().move_panel_to_group(
                PanelId::RmlUiStudio,
                ce_gid,
                DockDropZone::Right,
            ) {
                self.active_workspace_mut()
                    .root
                    .open_tab_with(PanelId::CodeEditor, PanelId::RmlUiStudio);
            }
        } else {
            self.active_workspace_mut()
                .root
                .open_tab_with(PanelId::CodeEditor, PanelId::RmlUiStudio);
        }
        self.sync_ui_studio_sources_now(cx);
        cx.notify();
    }

    /// Immediately pushes the active Code Editor RML/HTML + CSS/RCSS buffers to `RmlUiPreviewSession`.
    pub fn sync_ui_studio_sources_now(&mut self, cx: &mut Context<Self>) {
        if let Some(src) = self.code_editor_panel.read(cx).active_ui_studio_sources() {
            self.last_ui_studio_hash = src.content_hash;
            self.pending_ui_studio_sync_at = None;
            let base_str = src.base_dir.to_string_lossy().into_owned();
            let doc_str = src.rml_path.to_string_lossy().into_owned();
            let label = src
                .rml_path
                .file_name()
                .and_then(|n| n.to_str())
                .unwrap_or("preview.rml")
                .to_string();
            self.engine
                .borrow()
                .ui_studio_set_sources(&src.rml, &src.rcss, &base_str, &doc_str);
            self.rmlui_studio_panel.update(cx, |st, cx| {
                st.set_active_document_info(label, Some(src.base_dir));
                st.refresh_inspection_data();
                cx.notify();
            });
            self.ui_inspector_panel.update(cx, |_, cx| cx.notify());
        }
    }

    pub fn start_play_mode(&mut self, window: &mut Window, cx: &mut Context<Self>) {
        if let Some(existing) = self.floating_windows.get(&PanelId::GameViewport).copied() {
            let _ = existing.update(cx, |_, win, _| win.activate_window());
        } else if self
            .active_workspace()
            .root
            .contains_panel(PanelId::GameViewport)
        {
            self.active_workspace_mut()
                .root
                .focus_panel(PanelId::GameViewport);
        } else if !self
            .active_workspace_mut()
            .root
            .add_tab_next_to(PanelId::Viewport, PanelId::GameViewport)
        {
            self.active_workspace_mut()
                .root
                .open_tab_with(PanelId::Viewport, PanelId::GameViewport);
            self.active_workspace_mut()
                .root
                .focus_panel(PanelId::GameViewport);
        }

        self.engine.borrow().scene_play();
        self.engine.borrow().input_set_cursor_force_unlocked(false);
        self.active_vp_focus.set(ActiveViewportFocus::Game);
        self.last_scene_state = SceneState::Play;
        let fh = self.game_viewport_panel.read(cx).focus_handle.clone();
        window.focus(&fh, cx);
        self.game_viewport_panel.update(cx, |gv, cx| {
            gv.set_gameplay_focused(true);
            cx.notify();
        });
        notify_editor_views(EditorViewKind::Workspace, cx);
        notify_overlay_views(cx);
        cx.notify();
    }

    pub fn start_simulate_mode(&mut self, window: &mut Window, cx: &mut Context<Self>) {
        self.engine.borrow().scene_simulate();
        self.active_vp_focus.set(ActiveViewportFocus::Editor);
        self.last_scene_state = SceneState::Simulate;
        if self
            .active_workspace()
            .root
            .contains_panel(PanelId::Viewport)
        {
            self.active_workspace_mut()
                .root
                .focus_panel(PanelId::Viewport);
        }
        let fh = self.viewport_panel.read(cx).focus_handle(cx).clone();
        window.focus(&fh, cx);
        notify_editor_views(EditorViewKind::Workspace, cx);
        notify_overlay_views(cx);
        cx.notify();
    }

    pub fn restore_editor_focus_after_stop(&mut self, window: &mut Window, cx: &mut Context<Self>) {
        self.engine.borrow().input_set_cursor_force_unlocked(true);
        self.engine.borrow().set_gameplay_input_enabled(false);
        self.game_viewport_panel.update(cx, |gv, cx| {
            gv.release_capture();
            gv.set_gameplay_focused(false);
            cx.notify();
        });
        self.active_vp_focus.set(ActiveViewportFocus::Editor);
        self.last_scene_state = SceneState::Edit;
        if self
            .active_workspace()
            .root
            .contains_panel(PanelId::Viewport)
        {
            self.active_workspace_mut()
                .root
                .focus_panel(PanelId::Viewport);
        }
        let fh = self.viewport_panel.read(cx).focus_handle(cx).clone();
        window.focus(&fh, cx);
        notify_editor_views(EditorViewKind::Workspace, cx);
        notify_overlay_views(cx);
        cx.notify();
    }

    pub fn stop_play_or_simulate(&mut self, window: &mut Window, cx: &mut Context<Self>) {
        self.engine.borrow().scene_stop();
        self.restore_editor_focus_after_stop(window, cx);
    }

    pub fn open_script_file(&mut self, path: PathBuf, cx: &mut Context<Self>) {
        self.code_editor_panel.update(cx, |ce, cx| {
            ce.open_file(path, cx);
        });
        if let Some(existing) = self.floating_windows.get(&PanelId::CodeEditor).copied() {
            let _ = existing.update(cx, |_, win, _| win.activate_window());
            cx.notify();
            return;
        }
        if let Some(edge) = self
            .active_workspace()
            .sidebars
            .edge_of_panel(PanelId::CodeEditor)
        {
            // Ensure no stale duplicate remains in the center dock group.
            if self.active_workspace().root.contains_panel(PanelId::CodeEditor) {
                self.active_workspace_mut().root.remove_panel(PanelId::CodeEditor);
                self.active_workspace_mut().root.prune();
            }
            self.active_workspace_mut()
                .sidebars
                .edge_mut(edge)
                .activate_panel(PanelId::CodeEditor);
            cx.notify();
            return;
        }
        if self
            .active_workspace()
            .root
            .contains_panel(PanelId::CodeEditor)
        {
            self.active_workspace_mut()
                .root
                .focus_panel(PanelId::CodeEditor);
            cx.notify();
            return;
        }
        // Focus the dedicated Scripting stage (which hides Scene Hierarchy & Viewport).
        self.switch_stage(EditorStage::Scripting, cx);
        self.active_workspace_mut()
            .root
            .open_tab_with(PanelId::Viewport, PanelId::CodeEditor);
        cx.notify();
    }

    fn active_asset_editor_handle(&self) -> Option<u64> {
        fn find_active(node: &DockNode) -> Option<u64> {
            match node {
                DockNode::Tabs { tabs, active, .. } => {
                    if let Some(PanelId::AssetEditor(h)) =
                        tabs.get((*active).min(tabs.len().saturating_sub(1)))
                    {
                        Some(*h)
                    } else {
                        None
                    }
                }
                DockNode::Split { children, .. } => {
                    children.iter().find_map(|c| find_active(&c.node))
                }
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
        handles.extend(self.project_hub_panel.read(cx).focus_handles(cx));
        handles.extend(self.code_editor_panel.read(cx).focus_handles(cx));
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
        handles.into_iter().any(|fh| fh.is_focused(window)) || is_global_numeric_focused(window, cx)
    }

    fn tick_frame(&mut self, window: &mut Window, cx: &mut Context<Self>) {
        self.next_frame_scheduled = false;
        if self.closing {
            return;
        }
        {
            let weak = cx.entity().downgrade();
            self.next_frame_scheduled = true;
            window.on_next_frame(move |window, cx| {
                let _ = weak.update(cx, |this, cx| this.tick_frame(window, cx));
            });
        }

        let now = Instant::now();
        let is_focused = window.is_window_active()
            || self.floating_windows.values().any(|fh| {
                fh.update(cx, |_, fw, _| fw.is_window_active())
                    .unwrap_or(false)
            });

        const UNFOCUSED_TICK_INTERVAL: Duration = Duration::from_millis(50); // ~20 FPS when unfocused
        if !is_focused && now.duration_since(self.last_tick) < UNFOCUSED_TICK_INTERVAL {
            return;
        }

        let dt = (now - self.last_tick).as_secs_f32();
        self.last_tick = now;

        let overlay_rev = self.overlay.borrow().revision;
        if overlay_rev != self.last_overlay_revision {
            self.last_overlay_revision = overlay_rev;
            notify_overlay_views(cx);
        }

        // Poll async C# builds and project open/create jobs so the UI stays fully responsive.
        if self.code_editor_panel.read(cx).is_building_csharp {
            self.code_editor_panel.update(cx, |ce, cx| ce.poll_build_status(cx));
        }
        if self.active_project_op_in_flight {
            let (state, op_kind, rev, proj_path, status_msg, err_msg) =
                self.engine.borrow().project_async_op_status();
            if state == 1 {
                let title = if op_kind == 2 {
                    format!("Creating {}...", self.active_project_op_name)
                } else {
                    format!("Opening {}...", self.active_project_op_name)
                };
                let next_loading = Some(LoadingNotificationState {
                    title,
                    detail: if status_msg.is_empty() {
                        "Working...".to_string()
                    } else {
                        status_msg
                    },
                    progress: None,
                    count_label: None,
                });
                let changed = {
                    let mut ov = self.overlay.borrow_mut();
                    if ov.loading_notification != next_loading {
                        ov.loading_notification = next_loading;
                        true
                    } else {
                        false
                    }
                };
                if changed {
                    notify_overlay_views(cx);
                }
            } else if rev != self.active_project_op_revision && (state == 2 || state == 3) {
                self.active_project_op_revision = rev;
                self.active_project_op_in_flight = false;
                if state == 2 {
                    let final_path = if proj_path.is_empty() {
                        self.active_project_op_path.clone()
                    } else {
                        proj_path
                    };
                    self.finalize_async_project_op(op_kind, &final_path, window, cx);
                } else {
                    let fallback = if op_kind == 2 {
                        format!("Failed to create project '{}'.", self.active_project_op_name)
                    } else {
                        format!("Failed to open project '{}'.", self.active_project_op_name)
                    };
                    let err = if err_msg.is_empty() { fallback } else { err_msg };
                    self.project_hub_panel.update(cx, |ph, cx| {
                        ph.status_error = Some(err);
                        cx.notify();
                    });
                    self.overlay.borrow_mut().loading_notification = None;
                    notify_overlay_views(cx);
                    cx.notify();
                }
            }
        }

        // Reconcile floating window dock-backs / closures
        let redock_list: Vec<PanelId> = self.pending_redock.borrow_mut().drain(..).collect();
        let had_redock = !redock_list.is_empty();
        for panel in redock_list {
            self.floating_windows.remove(&panel);
            let sidebar_origin = self.last_sidebar_origins.remove(&panel);
            let origin_opt = self.last_dock_origins.remove(&panel);
            let ws = self.active_workspace_mut();
            if let Some(edge) = sidebar_origin {
                ws.move_panel_to_sidebar(panel, edge);
            } else {
                if !ws.root.contains_panel(panel) {
                    if let Some(origin) = origin_opt {
                        let mut next_gid = ws.root.max_group_id() + 1;
                        ws.root.restore_dock_origin(panel, &origin, &mut next_gid);
                    } else {
                        ws.root.add_panel_fallback(panel);
                    }
                }
                ws.root.focus_panel(panel);
            }
        }
        let closed_floats: Vec<PanelId> =
            self.pending_float_closed.borrow_mut().drain(..).collect();
        let had_closed_float = !closed_floats.is_empty();
        for panel in closed_floats {
            self.floating_windows.remove(&panel);
            if let PanelId::AssetEditor(h) = panel {
                self.engine.borrow().asset_editor_close(h, false);
                self.asset_editors.borrow_mut().remove(&h);
            }
        }

        let is_actively_resizing = self.active_splitter_drag.is_some()
            || self.active_sidebar_resize.is_some()
            || gpui_platform::is_window_resizing();
        // Path 1: Camera perspective updates live on every frame while resizing.
        if let Some((cw, ch)) = self.viewport_panel.update(cx, |vp, _| vp.take_camera_resize()) {
            self.engine.borrow_mut().resize_camera(cw, ch);
        }
        // Path 2: GPU texture reallocation waits for mouse-up / settle.
        if let Some((rw, rh)) = self
            .viewport_panel
            .update(cx, |vp, _| vp.take_texture_resize(now, is_actively_resizing))
        {
            self.engine.borrow_mut().resize(rw, rh);
        }

        let editor_vp_visible = self.is_panel_visible(PanelId::Viewport);
        self.engine.borrow().editor_viewport_set_active(editor_vp_visible);

        let game_vp_open = self.is_panel_visible(PanelId::GameViewport);
        self.engine.borrow().game_viewport_set_active(game_vp_open);
        if game_vp_open {
            if let Some((gcw, gch)) = self
                .game_viewport_panel
                .update(cx, |gv, _| gv.take_camera_resize())
            {
                self.engine.borrow().game_viewport_resize_camera(gcw, gch);
            }
            if let Some((gw, gh)) = self
                .game_viewport_panel
                .update(cx, |gv, _| gv.take_texture_resize(now, is_actively_resizing))
            {
                self.engine.borrow().game_viewport_resize(gw, gh);
            }
        }

        // Gate every hosted asset editor GPU preview by actual dock/floating visibility.
        let ae_handles: Vec<u64> = self.asset_editors.borrow().keys().copied().collect();
        for h in ae_handles {
            let vis = self.is_panel_visible(PanelId::AssetEditor(h));
            self.engine.borrow().asset_editor_set_active(h, vis);
        }

        if self.rmlui_studio_panel.read(cx).take_manual_reload_requested() {
            self.sync_ui_studio_sources_now(cx);
        }

        let ui_studio_visible = self.is_panel_visible(PanelId::RmlUiStudio);
        self.engine.borrow().ui_studio_set_active(ui_studio_visible);
        if ui_studio_visible && self.rmlui_studio_panel.read(cx).auto_reload {
            if let Some(src) = self.code_editor_panel.read(cx).active_ui_studio_sources() {
                if src.content_hash != self.last_ui_studio_hash {
                    if let Some(t) = self.pending_ui_studio_sync_at {
                        if now.duration_since(t) >= Duration::from_millis(120) {
                            self.sync_ui_studio_sources_now(cx);
                        }
                    } else {
                        self.pending_ui_studio_sync_at = Some(now);
                    }
                }
            }
        }

        // Gameplay input rule: NEVER accept gameplay input while focused on Editor Viewport.
        // Gameplay input is enabled ONLY when Game Viewport is visible and explicitly focused during Play/Simulate.
        let scene_state_now = self.engine.borrow().scene_state();
        let prev_scene_state = self.last_scene_state;
        self.last_scene_state = scene_state_now;
        if prev_scene_state != SceneState::Edit && scene_state_now == SceneState::Edit {
            self.restore_editor_focus_after_stop(window, cx);
        }
        let input_unblocked = is_focused
            && !self.is_modal_active()
            && !self.overlay.borrow().has_blocking_overlay()
            && !self.is_text_input_focused(window, cx);
        let gameplay_input_active = input_unblocked
            && game_vp_open
            && scene_state_now != SceneState::Edit
            && self.active_vp_focus.get() == ActiveViewportFocus::Game;
        if (scene_state_now == SceneState::Edit || !is_focused)
            && self.active_vp_focus.get() == ActiveViewportFocus::Game
        {
            if scene_state_now == SceneState::Edit {
                self.active_vp_focus.set(ActiveViewportFocus::None);
            }
            self.game_viewport_panel.read(cx).release_capture();
        }
        self.engine
            .borrow()
            .set_gameplay_input_enabled(gameplay_input_active);
        self.game_viewport_panel.update(cx, |gv, _| {
            gv.set_gameplay_focused(gameplay_input_active);
        });

        // Poll relative camera drag delta, game cursor capture, and live key state right before tick.
        self.viewport_panel.read(cx).poll_camera_drag();
        self.game_viewport_panel
            .read(cx)
            .poll_game_capture(is_focused, gameplay_input_active);
        let allow_nav_keys = input_unblocked
            && (self.viewport_panel.read(cx).is_camera_dragging() || gameplay_input_active);
        self.viewport_panel.read(cx).sync_nav_keys(allow_nav_keys);

        let tick_res = self.engine.borrow_mut().tick(dt);
        if tick_res.surface.is_some() {
            self.shared_surface = tick_res.surface;
        }
        if game_vp_open {
            if let Some(gs) = self.engine.borrow().game_viewport_shared_surface() {
                self.game_shared_surface = Some(gs);
            }
        } else {
            self.game_shared_surface = None;
        }
        if ui_studio_visible {
            let ss = self.engine.borrow().ui_studio_shared_surface();
            self.rmlui_studio_panel.update(cx, |st, cx| {
                st.set_shared_surface(ss);
                cx.notify();
            });
        }
        if let Some(uuid) = tick_res.selected_entity {
            *self.inspector_target.borrow_mut() = if uuid == 0 {
                InspectorTarget::None
            } else {
                InspectorTarget::Entity(uuid)
            };
        }

        let mut had_reveal = false;
        let reveal_opt = self.overlay.borrow_mut().pending_reveal_asset.take();
        if let Some(reveal_handle) = reveal_opt {
            let abs_opt = self.engine.borrow().project_asset_abs_path(reveal_handle);
            if let Some(abs_path) = abs_opt {
                if !self
                    .active_workspace()
                    .root
                    .contains_panel(PanelId::ContentBrowser(0))
                {
                    self.active_workspace_mut()
                        .sidebars
                        .bottom
                        .activate_panel(PanelId::ContentBrowser(0));
                } else {
                    self.active_workspace_mut()
                        .root
                        .focus_panel(PanelId::ContentBrowser(0));
                }
                let cb = self.ensure_content_browser(0, cx);
                cb.update(cx, |panel, cx| panel.reveal_asset_path(abs_path, cx));
                had_reveal = true;
            }
        }

        let mut had_timeline = false;
        if std::mem::take(&mut self.overlay.borrow_mut().pending_open_timeline) {
            if let Some(win_handle) = self.floating_windows.get(&PanelId::AnimTimeline).copied() {
                let _ = win_handle.update(cx, |_, win, _| {
                    win.activate_window();
                });
            } else {
                // Always open Animation Timeline in the bottom dock alongside Content Browser & Console.
                self.active_workspace_mut()
                    .sidebars
                    .bottom
                    .activate_panel(PanelId::AnimTimeline);
            }
            had_timeline = true;
        }

        let (rev, current_proj, scene_state, toolbar_state) = {
            let eng = self.engine.borrow();
            (
                eng.scene_revision(),
                eng.project_directory(),
                eng.scene_state(),
                (
                    eng.nav_mode,
                    eng.gizmo_op,
                    eng.snap_enabled,
                    eng.can_undo(),
                    eng.can_redo(),
                ),
            )
        };
        let revision_changed = rev != self.last_scene_revision;
        let project_changed = current_proj != self.last_project_dir;
        let toolbar_changed = toolbar_state != self.last_toolbar_state;
        if toolbar_changed {
            self.last_toolbar_state = toolbar_state;
        }

        let play_sync_due = scene_state != SceneState::Edit
            && now.duration_since(self.last_play_sync) >= Duration::from_millis(160);
        let hierarchy_dirty = self.engine.borrow().take_hierarchy_dirty();
        if revision_changed || hierarchy_dirty || play_sync_due {
            if revision_changed {
                self.last_scene_revision = rev;
                self.cached_prefab_isolation = read_prefab_isolation_tuple(&self.engine.borrow());
            }
            if play_sync_due {
                self.last_play_sync = now;
            }
            *self.hierarchy_cache.borrow_mut() = self.engine.borrow().scene_hierarchy();
        }
        if project_changed {
            self.last_project_dir = current_proj;
            self.sync_all_content_browsers(cx);
        }

        let status_poll_due = tick_res.fps_updated
            || revision_changed
            || project_changed
            || self.last_engine_busy
            || self.last_gi_baking
            || now.duration_since(self.last_status_poll) >= Duration::from_millis(250);
        let mut asset_count_changed = false;
        if status_poll_due {
            self.last_status_poll = now;
            self.engine.borrow_mut().sync_nav_mode();
            let (eng_status, gi_status, fps, vsync, count_changed) = {
                let eng = self.engine.borrow();
                let live_fps = eng.last_fps();
                (
                    eng.engine_status(),
                    eng.gi_status(),
                    if live_fps > 0.1 { live_fps } else { eng.fps },
                    eng.is_vsync(),
                    eng.sync_asset_registry_if_revision_changed(),
                )
            };
            asset_count_changed = count_changed;
            let was_busy = self.last_engine_busy;
            self.last_engine_busy = eng_status.isLoading != 0 || eng_status.workerBusy != 0;
            let finished_worker = was_busy && !self.last_engine_busy;
            if finished_worker {
                self.rescan_all_content_browsers(cx);
            }
            self.last_gi_baking = gi_status.isBaking != 0;
            // Sync bottom-right loading notification with async engine/asset loader state.
            if !self.active_project_op_in_flight {
                let next_loading = if eng_status.isLoading != 0 || eng_status.workerBusy != 0 {
                    let raw = fixed_c_buf_to_string(&eng_status.status);
                    let detail = if raw.is_empty() {
                        "Working...".to_string()
                    } else {
                        raw.clone()
                    };
                    let total = eng_status.total as u64;
                    let completed = eng_status.completed as u64;
                    let is_importing = raw.starts_with("Importing ");
                    let prog = if eng_status.isLoading != 0 && total > 0 {
                        Some(eng_status.progress.clamp(0.0, 1.0))
                    } else if eng_status.workerBusy != 0 && eng_status.progress > 0.001 {
                        Some(eng_status.progress.clamp(0.0, 1.0))
                    } else {
                        None
                    };
                    Some(LoadingNotificationState {
                        title: if eng_status.isLoading != 0 {
                            "Loading Assets".to_string()
                        } else if is_importing {
                            "Importing Asset".to_string()
                        } else {
                            "Processing".to_string()
                        },
                        detail,
                        progress: prog,
                        count_label: if eng_status.isLoading != 0 && total > 0 {
                            Some(format!("{completed}/{total}"))
                        } else if eng_status.workerBusy != 0 && eng_status.activeJobs > 1 {
                            Some(format!("{} jobs", eng_status.activeJobs))
                        } else {
                            None
                        },
                    })
                } else {
                    None
                };
                let changed = {
                    let mut ov = self.overlay.borrow_mut();
                    if ov.loading_notification != next_loading {
                        ov.loading_notification = next_loading;
                        true
                    } else {
                        false
                    }
                };
                if changed {
                    notify_overlay_views(cx);
                }
            }
            let entity_count = count_entities_in_tree(&self.hierarchy_cache.borrow());
            let code_dirty = self.code_editor_panel.read(cx).dirty_unsaved_items();
            self.status_bar_panel.update(cx, |sb, cx| {
                sb.sync_snapshot(
                    entity_count,
                    fps,
                    vsync,
                    eng_status,
                    Some(gi_status),
                    code_dirty,
                    cx,
                );
            });
        }

        if tick_res.logs_changed {
            self.last_logs_revision = self.engine.borrow().logs_revision;
            self.console_panel.update(cx, |_, cx| cx.notify());
        }

        let stats_poll_due = now.duration_since(self.last_stats_poll) >= Duration::from_millis(250);
        if stats_poll_due {
            self.last_stats_poll = now;
        }

        let hierarchy_needs_update = revision_changed
            || hierarchy_dirty
            || play_sync_due
            || tick_res.selected_entity.is_some()
            || project_changed;
        if hierarchy_needs_update {
            self.hierarchy_panel.update(cx, |_, cx| cx.notify());
            for insp in self.inspectors.values() {
                insp.update(cx, |_, cx| cx.notify());
            }
        }
        if project_changed || asset_count_changed {
            self.asset_registry_panel.update(cx, |_, cx| cx.notify());
            if asset_count_changed {
                self.rescan_all_content_browsers(cx);
            }
        }

        if revision_changed || (stats_poll_due && self.scene_renderer_panel.read(cx).is_stats_tab())
        {
            self.scene_renderer_panel.update(cx, |_, cx| cx.notify());
        }

        let network_open = self
            .active_workspace()
            .root
            .contains_panel(PanelId::Network)
            || self.floating_windows.contains_key(&PanelId::Network);
        if network_open && stats_poll_due {
            self.network_panel.update(cx, |_, cx| cx.notify());
        }

        let prefab_iso = self.cached_prefab_isolation.clone();
        self.viewport_panel.update(cx, |vp, cx| {
            vp.set_frame_state(tick_res.surface, prefab_iso);
            cx.notify();
        });
        if game_vp_open {
            let gs = self.game_shared_surface;
            self.game_viewport_panel.update(cx, |gv, cx| {
                gv.set_shared_surface(gs);
                cx.notify();
            });
        }

        let active_ae = self.active_asset_editor_handle();
        let ae_list: Vec<(u64, Entity<AssetEditorPanel>)> = {
            let map = self.asset_editors.borrow();
            map.iter()
                .filter(|(h, _)| {
                    Some(**h) == active_ae
                        || self
                            .floating_windows
                            .contains_key(&PanelId::AssetEditor(**h))
                })
                .map(|(h, ent)| (*h, ent.clone()))
                .collect()
        };
        // Repaint live 3D/Widget preview asset editors every frame (matching Viewport/GameViewport)
        // so camera orbit/zoom runs at full framerate, while only re-serializing JSON metadata when
        // state changes or on the 250 ms stats poll (which keeps live LOD metrics fresh).
        let ae_state_refresh = revision_changed || stats_poll_due || tick_res.ui_dirty;
        for (_, ae) in &ae_list {
            if ae_state_refresh {
                ae.update(cx, |panel, cx| {
                    panel.mark_state_dirty();
                    cx.notify();
                });
            } else if ae.read(cx).has_live_surface() {
                ae.update(cx, |_, cx| cx.notify());
            }
        }
        if stats_poll_due && !ae_list.is_empty() {
            for insp in self.inspectors.values() {
                insp.update(cx, |_, cx| cx.notify());
            }
        }
        let tl_open = self
            .active_workspace()
            .sidebars
            .is_panel_visible(PanelId::AnimTimeline)
            || self
                .active_workspace()
                .root
                .contains_panel(PanelId::AnimTimeline)
            || self.floating_windows.contains_key(&PanelId::AnimTimeline);
        let tl_poll_due = now.duration_since(self.last_anim_timeline_poll) >= Duration::from_millis(33);
        if tl_open && !ae_list.is_empty() && tl_poll_due {
            self.last_anim_timeline_poll = now;
            self.anim_timeline_panel.update(cx, |_, cx| cx.notify());
        }

        let thumb_poll_due = now.duration_since(self.last_thumb_poll) >= Duration::from_millis(150);
        if thumb_poll_due {
            self.last_thumb_poll = now;
            self.engine.borrow().begin_thumbnail_frame(8);
        }
        let cb_list: Vec<_> = self.content_browsers.values().cloned().collect();
        for cb in cb_list {
            if project_changed {
                cb.update(cx, |p, cx| {
                    p.set_allow_thumb_poll(true);
                    cx.notify();
                });
            } else if thumb_poll_due && cb.read(cx).has_pending_thumbnails() {
                cb.update(cx, |p, cx| {
                    p.set_allow_thumb_poll(true);
                    cx.notify();
                });
            }
        }

        let float_entries: Vec<(PanelId, WindowHandle<FloatingPanelWindow>)> = self
            .floating_windows
            .iter()
            .map(|(p, h)| (*p, *h))
            .collect();
        for (panel, fh) in float_entries {
            let should_notify = match panel {
                PanelId::Viewport => true,
                PanelId::GameViewport => game_vp_open,
                PanelId::Console => tick_res.logs_changed,
                PanelId::Hierarchy | PanelId::Inspector(_) => hierarchy_needs_update,
                PanelId::AssetRegistry => project_changed || asset_count_changed,
                PanelId::SceneRenderer => {
                    revision_changed
                        || (stats_poll_due && self.scene_renderer_panel.read(cx).is_stats_tab())
                }
                PanelId::Network => stats_poll_due,
                PanelId::AnimTimeline => !ae_list.is_empty() && tl_poll_due,
                PanelId::Export | PanelId::ProjectHub => project_changed,
                PanelId::CodeEditor => false,
                PanelId::RmlUiStudio | PanelId::UiInspector => ui_studio_visible,
                PanelId::AssetEditor(_) => true,
                PanelId::BatchAssetEditor => project_changed || asset_count_changed || revision_changed,
                PanelId::ContentBrowser(_) => project_changed,
            };
            if should_notify {
                let _ = fh.update(cx, |_, _, cx| cx.notify());
            }
        }

        if had_redock
            || had_closed_float
            || had_reveal
            || had_timeline
            || revision_changed
            || project_changed
            || toolbar_changed
            || tick_res.gizmo_changed
        {
            cx.notify();
        }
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
        *self.hierarchy_cache.borrow_mut() = self.engine.borrow().scene_hierarchy();
    }

    fn save_all_dirty(&self, cx: &mut Context<Self>) {
        let dirty = self.engine.borrow().dirty_assets_list();
        let handles: Vec<u64> = dirty
            .iter()
            .filter(|i| {
                matches!(
                    i.kind,
                    crate::ui::unsaved_assets::UnsavedKind::Asset
                        | crate::ui::unsaved_assets::UnsavedKind::HostedEditor
                )
            })
            .map(|i| i.handle)
            .collect();
        self.engine.borrow().save_dirty_assets(&handles, true, true);
        self.code_editor_panel
            .update(cx, |ce, _| ce.save_all_dirty());
    }

    fn guard_unsaved_changes(
        &mut self,
        title: &'static str,
        message: &'static str,
        on_proceed: impl Fn(&mut Self, &mut Window, &mut Context<Self>) + 'static,
        window: &mut Window,
        cx: &mut Context<Self>,
    ) {
        let mut dirty = self.engine.borrow().dirty_assets_list();
        dirty.extend(self.code_editor_panel.read(cx).dirty_unsaved_items());
        if dirty.is_empty() {
            on_proceed(self, window, cx);
            return;
        }
        let action = Rc::new(on_proceed);
        let ws_save = cx.entity().downgrade();
        let ws_disc = cx.entity().downgrade();
        let action_s = action.clone();
        let action_d = action;
        let modal = crate::ui::modal::ModalState::unsaved_changes(
            title,
            message,
            dirty,
            move |win, cx| {
                let _ = ws_save.update(cx, |this, cx| {
                    this.save_all_dirty(cx);
                    action_s(this, win, cx);
                });
            },
            move |win, cx| {
                let _ = ws_disc.update(cx, |this, cx| {
                    action_d(this, win, cx);
                });
            },
        );
        self.overlay.borrow_mut().open_modal(modal);
        notify_overlay_views(cx);
        cx.notify();
    }

    fn create_project_now(
        &mut self,
        name: &str,
        parent: &str,
        _window: &mut Window,
        cx: &mut Context<Self>,
    ) {
        if let Err(err) = crate::recent_projects::validate_project_name(name) {
            self.project_hub_panel.update(cx, |ph, cx| {
                ph.status_error = Some(err);
                cx.notify();
            });
            return;
        }
        if self.active_project_op_in_flight {
            return;
        }
        let ok = self.engine.borrow_mut().project_new_async(name, parent);
        if !ok {
            let raw_err = self.engine.borrow().last_error();
            let err = if raw_err.is_empty() {
                format!("Failed to create project '{name}'.")
            } else {
                raw_err
            };
            self.project_hub_panel.update(cx, |ph, cx| {
                ph.status_error = Some(err);
                cx.notify();
            });
            return;
        }
        let ixproj = format!(
            "{}/{name}/{name}.ixproj",
            parent.trim_end_matches(['/', '\\']).replace('\\', "/")
        );
        self.active_project_op_in_flight = true;
        self.active_project_op_name = name.to_string();
        self.active_project_op_path = ixproj;
        self.overlay.borrow_mut().loading_notification = Some(LoadingNotificationState {
            title: format!("Creating {name}..."),
            detail: "Generating project structure & default scene".to_string(),
            progress: None,
            count_label: None,
        });
        notify_overlay_views(cx);
        cx.notify();
    }

    fn open_project_now(&mut self, path_str: &str, _window: &mut Window, cx: &mut Context<Self>) {
        if !PathBuf::from(path_str)
            .extension()
            .is_some_and(|e| e.eq_ignore_ascii_case("ixproj"))
        {
            log::warn!("Refused invalid project file extension: {path_str}");
            return;
        }
        if self.active_project_op_in_flight {
            return;
        }
        let display_name = PathBuf::from(path_str)
            .file_stem()
            .map(|s| s.to_string_lossy().into_owned())
            .unwrap_or_else(|| "Project".to_string());
        let ok = self.engine.borrow_mut().project_open_async(path_str);
        if !ok {
            let raw_err = self.engine.borrow().last_error();
            let err = if raw_err.is_empty() {
                format!("Failed to open project '{display_name}'.")
            } else {
                raw_err
            };
            self.project_hub_panel.update(cx, |ph, cx| {
                ph.status_error = Some(err);
                cx.notify();
            });
            return;
        }
        self.active_project_op_in_flight = true;
        self.active_project_op_name = display_name.clone();
        self.active_project_op_path = path_str.to_string();
        self.overlay.borrow_mut().loading_notification = Some(LoadingNotificationState {
            title: format!("Opening {display_name}..."),
            detail: "Loading project, scene & assets".to_string(),
            progress: None,
            count_label: None,
        });
        notify_overlay_views(cx);
        cx.notify();
    }

    fn finalize_async_project_op(
        &mut self,
        op_kind: i32,
        path_str: &str,
        window: &mut Window,
        cx: &mut Context<Self>,
    ) {
        *self.inspector_target.borrow_mut() = InspectorTarget::None;
        self.sync_all_content_browsers(cx);
        *self.hierarchy_cache.borrow_mut() = self.engine.borrow().scene_hierarchy();
        if op_kind == 1 {
            self.layout = load_editor_layout(self.engine.borrow().project_directory().as_deref());
            Self::sanitize_layout(&mut self.layout);
            if let Some(proj) = self.engine.borrow().project_directory() {
                let _ = load_and_apply_editor_states(&proj, &self.engine.borrow());
                let _ = self.engine.borrow().load_game_settings();
            }
        } else if op_kind == 2 {
            self.active_workspace_mut()
                .sidebars
                .left
                .activate_panel(PanelId::Hierarchy);
        }
        let proj_name = self
            .engine
            .borrow()
            .project_name()
            .unwrap_or_else(|| self.active_project_op_name.clone());
        window.set_window_title(&format!("Ignite Editor — {proj_name}"));
        self.project_hub_panel.update(cx, |ph, cx| {
            ph.status_error = None;
            ph.record_recent_project(&proj_name, path_str, cx);
        });
        let eng_status = self.engine.borrow().engine_status();
        if eng_status.isLoading == 0 && eng_status.workerBusy == 0 {
            self.overlay.borrow_mut().loading_notification = None;
            notify_overlay_views(cx);
        }
        cx.notify();
    }

    fn execute_command(&mut self, cmd: MenuCommand, window: &mut Window, cx: &mut Context<Self>) {
        self.overlay.borrow_mut().close_context_menu();
        *self.active_top_menu.borrow_mut() = None;
        notify_overlay_views(cx);

        match cmd {
            MenuCommand::NewScene => {
                self.guard_unsaved_changes(
                    "Unsaved Changes",
                    "Save your changes before creating a new scene?",
                    |this, _, cx| {
                        this.engine.borrow_mut().scene_new();
                        *this.inspector_target.borrow_mut() = InspectorTarget::None;
                        *this.hierarchy_cache.borrow_mut() = this.engine.borrow().scene_hierarchy();
                        cx.notify();
                    },
                    window,
                    cx,
                );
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
                    filters: vec![gpui::FileDialogFilter {
                        name: "Ignite Scene".into(),
                        extensions: vec!["ixscene".into()],
                    }],
                    starting_directory: initial_dir.is_dir().then_some(initial_dir),
                });
                cx.spawn(async move |this, cx| match rx.await {
                    Ok(Ok(Some(paths))) => {
                        if let Some(path) = paths.into_iter().next() {
                            if !path
                                .extension()
                                .is_some_and(|e| e.eq_ignore_ascii_case("ixscene"))
                            {
                                log::warn!(
                                    "Refused non-.ixscene file in Open Scene: {}",
                                    path.display()
                                );
                                return;
                            }
                            let _ = this.update(cx, |ws, cx| {
                                ws.engine.borrow_mut().scene_open(&path.to_string_lossy());
                                *ws.inspector_target.borrow_mut() = InspectorTarget::None;
                                *ws.hierarchy_cache.borrow_mut() =
                                    ws.engine.borrow().scene_hierarchy();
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
                self.save_scene_or_prompt_as(window, cx);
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
                    Ok(Ok(Some(mut path))) => {
                        if path.extension().is_none() {
                            path.set_extension("ixscene");
                        }
                        if !path
                            .extension()
                            .is_some_and(|e| e.eq_ignore_ascii_case("ixscene"))
                        {
                            log::warn!(
                                "Refused invalid extension in Save Scene As: {}",
                                path.display()
                            );
                            return;
                        }
                        let _ = this.update(cx, |ws, cx| {
                            ws.engine.borrow().scene_save_as(&path.to_string_lossy());
                            cx.notify();
                        });
                    }
                    Ok(Err(err)) => log::error!("Save Scene As dialog failed: {err}"),
                    _ => {}
                })
                .detach();
            }
            MenuCommand::NewProject => {
                self.active_workspace_mut()
                    .sidebars
                    .left
                    .activate_panel(PanelId::ProjectHub);
            }
            MenuCommand::OpenProject => {
                let rx = cx.prompt_for_paths(PathPromptOptions {
                    files: true,
                    directories: false,
                    multiple: false,
                    prompt: Some("Open Ignite Project (.ixproj)".into()),
                    filters: vec![gpui::FileDialogFilter {
                        name: "Ignite Project".into(),
                        extensions: vec!["ixproj".into()],
                    }],
                    ..Default::default()
                });
                let win_entity = cx.entity().clone();
                cx.spawn(async move |_, cx| match rx.await {
                    Ok(Ok(Some(paths))) => {
                        if let Some(path) = paths.into_iter().next() {
                            let path_str = path.to_string_lossy().into_owned();
                            let _ = win_entity.update(cx, |ws, cx| {
                                let ok = ws.engine.borrow_mut().project_open(&path_str);
                                if ok {
                                    *ws.inspector_target.borrow_mut() = InspectorTarget::None;
                                    ws.sync_all_content_browsers(cx);
                                    *ws.hierarchy_cache.borrow_mut() =
                                        ws.engine.borrow().scene_hierarchy();
                                    ws.layout = load_editor_layout(
                                        ws.engine.borrow().project_directory().as_deref(),
                                    );
                                    Self::sanitize_layout(&mut ws.layout);
                                    if let Some(proj) = ws.engine.borrow().project_directory() {
                                        let _ = load_and_apply_editor_states(
                                            &proj,
                                            &ws.engine.borrow(),
                                        );
                                        let _ = ws.engine.borrow().load_game_settings();
                                    }
                                    if let Some(name) = ws.engine.borrow().project_name() {
                                        ws.project_hub_panel.update(cx, |ph, cx| {
                                            ph.record_recent_project(&name, &path_str, cx);
                                        });
                                    }
                                    cx.notify();
                                }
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
                self.guard_unsaved_changes(
                    "Close Project",
                    "There are unsaved changes. Save before closing the project?",
                    |this, win, cx| {
                        this.persist_all_state(Some(win));
                        this.engine.borrow_mut().project_close();
                        *this.inspector_target.borrow_mut() = InspectorTarget::None;
                        this.sync_all_content_browsers(cx);
                        this.hierarchy_cache.borrow_mut().clear();
                        win.set_window_title("Ignite Editor");
                        this.active_workspace_mut()
                            .sidebars
                            .left
                            .activate_panel(PanelId::ProjectHub);
                        cx.notify();
                    },
                    window,
                    cx,
                );
            }
            MenuCommand::Exit => {
                self.guard_unsaved_changes(
                    "Exit Ignite Editor",
                    "Save your unsaved changes before exiting?",
                    |this, win, cx| {
                        this.persist_all_state(Some(win));
                        this.force_closing = true;
                        this.closing = true;
                        for (_, wh) in this.floating_windows.drain() {
                            let _ = wh.update(cx, |_, w, _| w.remove_window());
                        }
                        win.remove_window();
                        cx.quit();
                    },
                    window,
                    cx,
                );
            }
            MenuCommand::Undo => {
                self.engine.borrow().undo();
                *self.hierarchy_cache.borrow_mut() = self.engine.borrow().scene_hierarchy();
            }
            MenuCommand::Redo => {
                self.engine.borrow().redo();
                *self.hierarchy_cache.borrow_mut() = self.engine.borrow().scene_hierarchy();
            }
            MenuCommand::Duplicate => {
                let mut selected = self.engine.borrow().selected_entities();
                if selected.is_empty() {
                    if let InspectorTarget::Entity(id) = *self.inspector_target.borrow() {
                        if id != 0 {
                            selected.push(id);
                        }
                    }
                }
                // Drop the RefMut guard before borrowing `self.engine` to refresh the hierarchy.
                let new_id = self
                    .engine
                    .borrow_mut()
                    .duplicate_entities(&selected)
                    .last()
                    .copied();
                if let Some(new_id) = new_id {
                    *self.inspector_target.borrow_mut() = InspectorTarget::Entity(new_id);
                    *self.hierarchy_cache.borrow_mut() = self.engine.borrow().scene_hierarchy();
                    notify_scene_views(cx);
                }
            }
            MenuCommand::DeleteSelected => {
                let selected = self.engine.borrow().selected_entities();
                let deleted = self.engine.borrow_mut().delete_entities(&selected);
                if deleted {
                    *self.inspector_target.borrow_mut() = InspectorTarget::None;
                    *self.hierarchy_cache.borrow_mut() = self.engine.borrow().scene_hierarchy();
                }
            }
            MenuCommand::ToggleVsync => {
                let next = !self.engine.borrow().is_vsync();
                self.engine.borrow().set_vsync(next);
                gpui_platform::set_vsync_enabled(next);
            }
            MenuCommand::ToggleHierarchy => {
                self.active_workspace_mut().sidebars.left.toggle_collapse();
            }
            MenuCommand::ToggleInspector => {
                self.active_workspace_mut().sidebars.right.toggle_collapse();
            }
            MenuCommand::ToggleBottom => {
                self.active_workspace_mut()
                    .sidebars
                    .bottom
                    .toggle_collapse();
            }
            MenuCommand::ShowContentBrowser => {
                self.active_workspace_mut()
                    .sidebars
                    .bottom
                    .activate_panel(PanelId::ContentBrowser(0));
            }
            MenuCommand::ShowConsole => {
                self.active_workspace_mut()
                    .sidebars
                    .bottom
                    .activate_panel(PanelId::Console);
            }
            MenuCommand::TogglePanel(panel) => self.toggle_panel(panel),
            MenuCommand::AddInspector => {
                let next_slot = (0..=15u8)
                    .find(|s| {
                        !self
                            .active_workspace()
                            .root
                            .contains_panel(PanelId::Inspector(*s))
                    })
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
                let stage = self.layout.active_stage;
                *self.active_workspace_mut() = WorkspaceLayout::for_stage(stage);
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
                crate::panels::asset_importer::prompt_and_open_importer(
                    self.asset_importer_state.clone(),
                    self.engine.clone(),
                    None,
                    cx,
                );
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
            MenuCommand::ScenePlay => {
                self.start_play_mode(window, cx);
                return;
            }
            MenuCommand::SceneSimulate => {
                self.start_simulate_mode(window, cx);
                return;
            }
            MenuCommand::SceneStop => {
                self.stop_play_or_simulate(window, cx);
                return;
            }
        }
        cx.notify();
    }

    /// Commits outstanding Inspector number edits before routing other input.
    pub(crate) fn commit_inspector_numeric_edits(&self, cx: &mut App) {
        let insp_list: Vec<_> = self.inspectors.values().cloned().collect();
        for insp in insp_list {
            insp.update(cx, |ip, cx| {
                let _ = ip.commit_numeric_edit(cx);
            });
        }
    }

    /// Routes a root-window pointer move to an active Inspector scrub.
    pub(crate) fn handle_inspector_scrub_move(&self, ev: &MouseMoveEvent, cx: &mut App) {
        let insp_list: Vec<_> = self
            .inspectors
            .values()
            .filter(|insp| insp.read(cx).is_scrubbing())
            .cloned()
            .collect();
        for insp in insp_list {
            insp.update(cx, |ip, cx| ip.handle_root_mouse_move(ev, cx));
        }
    }

    /// Ends an Inspector scrub when the root window receives mouse-up.
    pub(crate) fn handle_inspector_scrub_up(&self, window: &mut Window, cx: &mut App) {
        let insp_list: Vec<_> = self.inspectors.values().cloned().collect();
        for insp in insp_list {
            insp.update(cx, |ip, cx| {
                let _ = ip.handle_root_mouse_up(window, cx);
            });
        }
    }

    fn toggle_panel(&mut self, panel: PanelId) {
        if panel == PanelId::Viewport && self.active_workspace().root.contains_panel(panel) {
            // Keep main Viewport open via View menu only if adding, or allow focus
            self.active_workspace_mut().root.focus_panel(panel);
            return;
        }
        if self.floating_windows.contains_key(&panel) {
            return;
        }
        // Respect the panel's current sidebar edge if the user moved it.
        if let Some(edge) = self.active_workspace().sidebars.edge_of_panel(panel) {
            let st = self.active_workspace_mut().sidebars.edge_mut(edge);
            if st.active_panel() == Some(panel) {
                st.toggle_collapse();
            } else {
                st.activate_panel(panel);
            }
            return;
        }
        if matches!(
            panel,
            PanelId::Hierarchy | PanelId::AssetRegistry | PanelId::ProjectHub
        ) {
            if self.active_workspace().sidebars.left.active_panel() == Some(panel) {
                self.active_workspace_mut().sidebars.left.toggle_collapse();
            } else {
                self.active_workspace_mut()
                    .sidebars
                    .left
                    .activate_panel(panel);
            }
            return;
        }
        if matches!(panel, PanelId::Inspector(_) | PanelId::SceneRenderer | PanelId::Network) {
            if self.active_workspace().sidebars.right.active_panel() == Some(panel) {
                self.active_workspace_mut().sidebars.right.toggle_collapse();
            } else {
                self.active_workspace_mut()
                    .sidebars
                    .right
                    .activate_panel(panel);
            }
            return;
        }
        if matches!(
            panel,
            PanelId::ContentBrowser(_) | PanelId::Console | PanelId::AnimTimeline
        ) {
            if self.active_workspace().sidebars.bottom.active_panel() == Some(panel) {
                self.active_workspace_mut()
                    .sidebars
                    .bottom
                    .toggle_collapse();
            } else {
                self.active_workspace_mut()
                    .sidebars
                    .bottom
                    .activate_panel(panel);
            }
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

        if mods.shift
            && key.eq_ignore_ascii_case("f1")
            && self.active_vp_focus.get() == ActiveViewportFocus::Game
        {
            self.active_vp_focus.set(ActiveViewportFocus::None);
            self.engine.borrow().input_set_cursor_force_unlocked(true);
            self.engine.borrow().set_gameplay_input_enabled(false);
            self.game_viewport_panel.update(cx, |gv, cx| {
                gv.release_capture();
                gv.set_gameplay_focused(false);
                cx.notify();
            });
            cx.notify();
            return;
        }

        if mods.control
            && !mods.alt
            && !mods.shift
            && key.eq_ignore_ascii_case("g")
            && !self.is_modal_active()
            && self.is_panel_visible(PanelId::CodeEditor)
        {
            self.code_editor_panel
                .update(cx, |ce, cx| ce.open_goto_bar(window, cx));
            cx.notify();
            return;
        }

        if key == "escape" {
            // During focused Play mode, forward ESC to the game for the in-game Pause menu
            // while keeping the cursor strictly confined inside the Game Viewport.
            // Use Shift+F1 to release focus entirely back to the GPUI Editor.
            if self.active_vp_focus.get() == ActiveViewportFocus::Game
                && self.engine.borrow().scene_state() != SceneState::Edit
                && !self.is_modal_active()
            {
                let mod_mask = gpui_mods_to_sdl(mods);
                self.engine
                    .borrow()
                    .inject_key(0x1B, true, mod_mask, ev.is_held);
                return;
            }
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
                notify_overlay_views(cx);
                cx.notify();
                return;
            }
            if self.active_workspace_mut().sidebars.close_all_flyouts() {
                cx.notify();
                return;
            }
            if self.rmlui_studio_panel.read(cx).has_visualizer() {
                self.rmlui_studio_panel
                    .update(cx, |st, cx| st.clear_visualizer(cx));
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

        // VSCode / Visual Studio sidebar collapse shortcuts.
        if mods.control && mods.alt && key == "b" {
            self.active_workspace_mut().sidebars.right.toggle_collapse();
            cx.notify();
            return;
        }
        if mods.control && !mods.alt && key == "b" {
            self.active_workspace_mut().sidebars.left.toggle_collapse();
            cx.notify();
            return;
        }
        if mods.control && !mods.alt && key == "j" {
            self.active_workspace_mut()
                .sidebars
                .bottom
                .toggle_collapse();
            cx.notify();
            return;
        }

        if mods.control && key == "z" && !self.is_text_input_focused(window, cx) {
            if let Some(ah) = self.active_asset_editor_handle() {
                if let Some(ed) = self.asset_editors.borrow().get(&ah).cloned() {
                    ed.update(cx, |p, cx| p.trigger_undo(cx));
                    cx.notify();
                    return;
                }
            }
            self.engine.borrow().undo();
            *self.hierarchy_cache.borrow_mut() = self.engine.borrow().scene_hierarchy();
            cx.notify();
            return;
        }
        if mods.control && key == "y" && !self.is_text_input_focused(window, cx) {
            if let Some(ah) = self.active_asset_editor_handle() {
                if let Some(ed) = self.asset_editors.borrow().get(&ah).cloned() {
                    ed.update(cx, |p, cx| p.trigger_redo(cx));
                    cx.notify();
                    return;
                }
            }
            self.engine.borrow().redo();
            *self.hierarchy_cache.borrow_mut() = self.engine.borrow().scene_hierarchy();
            cx.notify();
            return;
        }
        if mods.control && key == "s" {
            if let Some(ah) = self.active_asset_editor_handle() {
                if let Some(ed) = self.asset_editors.borrow().get(&ah).cloned() {
                    ed.update(cx, |p, cx| p.trigger_save(cx));
                    cx.notify();
                    return;
                }
            }
            self.save_scene_or_prompt_as(window, cx);
            self.persist_all_state(Some(window));
            cx.notify();
            return;
        }
        if mods.control && key.eq_ignore_ascii_case("d") && !self.is_text_input_focused(window, cx) {
            let mut selected = self.engine.borrow().selected_entities();
            if selected.is_empty() {
                if let InspectorTarget::Entity(id) = *self.inspector_target.borrow() {
                    if id != 0 {
                        selected.push(id);
                    }
                }
            }
            // Drop the RefMut guard before calling `self.engine.borrow().scene_hierarchy()`.
            // In Rust 2021, temporaries inside an `if let` scrutinee live for the whole block.
            let new_id = self
                .engine
                .borrow_mut()
                .duplicate_entities(&selected)
                .last()
                .copied();
            if let Some(new_id) = new_id {
                *self.inspector_target.borrow_mut() = InspectorTarget::Entity(new_id);
                *self.hierarchy_cache.borrow_mut() = self.engine.borrow().scene_hierarchy();
                notify_scene_views(cx);
                cx.notify();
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
        let gameplay_focused =
            scene_playing && self.active_vp_focus.get() == ActiveViewportFocus::Game;
        let is_nav_key = matches!(
            key,
            "w" | "a"
                | "s"
                | "d"
                | "shift"
                | "lshift"
                | "control"
                | "lctrl"
                | "alt"
                | "lalt"
                | "space"
        );
        if let Some(sdl_code) = gpui_key_to_sdl(key) {
            let mod_mask = gpui_mods_to_sdl(mods);
            // Skip OS auto-repeat spam for navigation keys — their held state is
            // reconciled directly from live hardware state in `sync_nav_keys()`.
            if gameplay_focused {
                if !(is_nav_key && ev.is_held) {
                    self.engine
                        .borrow()
                        .inject_key(sdl_code, true, mod_mask, ev.is_held);
                }
            } else if cam_dragging || (is_nav_key && !ev.is_held) {
                // Editor Viewport only drives editor camera navigation, never gameplay input.
                self.engine
                    .borrow()
                    .inject_key(sdl_code, true, mod_mask, ev.is_held);
            }
        }
        // When Game Viewport holds focus during Play, suppress editor gizmo/focus shortcuts.
        if gameplay_focused {
            return;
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
                    } else {
                        self.engine.borrow().focus_selected_entity();
                    }
                    cx.notify();
                }
                "f5" => {
                    let st = self.engine.borrow().scene_state();
                    if st == SceneState::Edit {
                        self.start_play_mode(window, cx);
                    } else {
                        self.stop_play_or_simulate(window, cx);
                    }
                    return;
                }
                "f6" => {
                    let st = self.engine.borrow().scene_state();
                    if st == SceneState::Edit {
                        self.start_simulate_mode(window, cx);
                    } else {
                        self.stop_play_or_simulate(window, cx);
                    }
                    return;
                }
                "v" => {
                    self.engine.borrow().set_vertex_snap_enabled(true);
                    cx.notify();
                }
                "delete" => {
                    let selected = self.engine.borrow().selected_entities();
                    if self.engine.borrow_mut().delete_entities(&selected) {
                        *self.inspector_target.borrow_mut() = InspectorTarget::None;
                        *self.hierarchy_cache.borrow_mut() = self.engine.borrow().scene_hierarchy();
                        cx.notify();
                    }
                }
                _ => {}
            }
        }
    }

    fn on_global_key_up(&mut self, ev: &KeyUpEvent, _window: &mut Window, _cx: &mut Context<Self>) {
        // Always forward key-up events to the native InputSystem even if focus moved
        // to a TextInput or modal while the key was held, preventing stuck WASD/modifier keys.
        let key = ev.keystroke.key.as_str();
        if key.eq_ignore_ascii_case("v") {
            self.engine.borrow().set_vertex_snap_enabled(false);
        }
        if let Some(sdl_code) = gpui_key_to_sdl(key) {
            let mod_mask = gpui_mods_to_sdl(&ev.keystroke.modifiers);
            self.engine
                .borrow()
                .inject_key(sdl_code, false, mod_mask, false);
        }
    }

    fn is_timeline_asset_type(&self, handle: u64) -> bool {
        let state = self.engine.borrow().asset_editor_state_json(handle);
        matches!(
            state.get("type").and_then(|v| v.as_str()),
            Some("SkeletalAnimation" | "AnimationMontage")
        )
    }

    /// Dispatches a panel identifier to its corresponding panel view.
    pub(crate) fn render_panel_content(
        &mut self,
        panel: PanelId,
        window: &mut Window,
        cx: &mut Context<Self>,
    ) -> AnyElement {
        match panel {
            PanelId::Viewport => cached_full_view(&self.viewport_panel),
            PanelId::Hierarchy => cached_full_view(&self.hierarchy_panel),
            PanelId::Inspector(slot) => {
                let insp = self.ensure_inspector(slot, cx);
                cached_full_view(&insp)
            }
            PanelId::ContentBrowser(slot) => {
                let cb = self.ensure_content_browser(slot, cx);
                cached_full_view(&cb)
            }
            PanelId::Console => cached_full_view(&self.console_panel),
            PanelId::SceneRenderer => cached_full_view(&self.scene_renderer_panel),
            PanelId::GameViewport => cached_full_view(&self.game_viewport_panel),
            PanelId::Network => cached_full_view(&self.network_panel),
            PanelId::AssetRegistry => cached_full_view(&self.asset_registry_panel),
            PanelId::BatchAssetEditor => crate::panels::asset_editors::batch_asset_editor::render_batch_asset_editor(
                &self.batch_editor_state,
                &self.engine,
                &self.overlay,
                window,
                cx,
            ),
            PanelId::Export => cached_full_view(&self.export_panel),
            PanelId::ProjectHub => cached_full_view(&self.project_hub_panel),
            PanelId::CodeEditor => cached_full_view(&self.code_editor_panel),
            PanelId::RmlUiStudio => cached_full_view(&self.rmlui_studio_panel),
            PanelId::UiInspector => cached_full_view(&self.ui_inspector_panel),
            PanelId::AnimTimeline => {
                if let Some(h) = self.active_asset_editor_handle().filter(|h| {
                    self.asset_editors.borrow().contains_key(h) && self.is_timeline_asset_type(*h)
                }) {
                    self.last_anim_timeline_handle = Some(h);
                    self.anim_timeline_panel
                        .update(cx, |tl, _| tl.set_target_handle(Some(h)));
                }
                cached_full_view(&self.anim_timeline_panel)
            }
            PanelId::AssetEditor(handle) => {
                if !self.asset_editors.borrow().contains_key(&handle) {
                    let _ = self.engine.borrow().asset_editor_open(handle);
                    let eng = self.engine.clone();
                    let ov = self.overlay.clone();
                    let tgt = self.inspector_target.clone();
                    let ent = cx.new(|_| {
                        let mut p = AssetEditorPanel::new(handle, eng, ov);
                        p.set_inspector_target(tgt);
                        p
                    });
                    self.asset_editors.borrow_mut().insert(handle, ent);
                }
                let ent = self.asset_editors.borrow().get(&handle).unwrap().clone();
                cached_full_view(&ent)
            }
        }
    }

    #[allow(clippy::too_many_arguments)]
    fn render_dock_node(
        &mut self,
        owner: DockTreeOwner,
        node: &DockNode,
        path: Vec<usize>,
        is_top_right: bool,
        sidebar_pinned: bool,
        sb_callbacks: Option<&SidebarCallbacks>,
        window: &mut Window,
        cx: &mut Context<Self>,
    ) -> AnyElement {
        match node {
            DockNode::Split { axis, children } => {
                let is_h = *axis == SplitAxis::Horizontal;
                let total_weight: f32 = children.iter().map(|c| c.weight.max(0.05)).sum();
                let split_map = self.split_bounds.clone();
                let path_bounds = path.clone();
                let owner_seed = owner.seed();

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
                                split_map
                                    .borrow_mut()
                                    .insert((owner, path_bounds.clone()), bounds);
                            },
                        )
                        .absolute()
                        .inset_0(),
                    );

                let child_count = children.len();
                for (i, ch) in children.iter().enumerate() {
                    if i > 0 {
                        let s_idx = i - 1;
                        let s_path = path.clone();
                        let s_bounds_map = self.split_bounds.clone();
                        let axis_val = *axis;
                        let splitter = div()
                            .id(("dock-split", owner_seed * 10_000 + path.len() * 100 + i))
                            .when(is_h, |d| d.w(px(4.0)).h_full().cursor_ew_resize())
                            .when(!is_h, |d| d.h(px(4.0)).w_full().cursor_ns_resize())
                            .rounded(px(2.0))
                            .bg(c(BG))
                            .hover(|s| s.bg(c(BORDER_STRONG)))
                            .on_mouse_down(
                                MouseButton::Left,
                                cx.listener(move |this, ev: &MouseDownEvent, _, cx| {
                                    cx.stop_propagation();
                                    let b = s_bounds_map
                                        .borrow()
                                        .get(&(owner, s_path.clone()))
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
                                        owner,
                                        path: s_path.clone(),
                                        splitter_idx: s_idx,
                                        axis: axis_val,
                                        last_pos: start,
                                        container_extent: extent,
                                    });
                                    if owner == DockTreeOwner::Center {
                                        this.viewport_panel
                                            .update(cx, |vp, _| vp.is_dragging_splitter = true);
                                    }
                                    cx.notify();
                                }),
                            );
                        container = container.child(splitter);
                    }

                    let mut child_path = path.clone();
                    child_path.push(i);
                    let child_is_top_right = is_top_right
                        && if is_h {
                            i + 1 == child_count
                        } else {
                            i == 0
                        };
                    let child_el = self.render_dock_node(
                        owner,
                        &ch.node,
                        child_path,
                        child_is_top_right,
                        sidebar_pinned,
                        sb_callbacks,
                        window,
                        cx,
                    );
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
                let is_sidebar = matches!(owner, DockTreeOwner::Sidebar(_));
                let sidebar_edge = match owner {
                    DockTreeOwner::Sidebar(e) => Some(e),
                    DockTreeOwner::Center => None,
                };
                let show_header = is_sidebar
                    || tabs.len() > 1
                    || active_panel.is_some_and(|p| p != PanelId::Viewport && p.can_close())
                    || self.active_tab_drag.as_ref().is_some_and(|d| d.dragging);
                let total_panel_count = self.active_workspace().root.panel_count();
                let allow_float_btn = is_sidebar || total_panel_count > 1;
                let ws_float_ctx = cx.entity().clone();
                let ov_tab_ctx = self.overlay.clone();
                let sb_ctx_menu = sb_callbacks.and_then(|c| c.on_tab_context_menu.clone());
                let sb_pin_cb = sb_callbacks.map(|c| c.on_toggle_pin.clone());
                let sb_col_cb = sb_callbacks.map(|c| c.on_toggle_collapse.clone());

                let active_stage = self.layout.active_stage;
                let body = active_panel
                    .map(|p| self.render_panel_content(p, window, cx))
                    .unwrap_or_else(|| {
                        let (title, hint) = match active_stage {
                            EditorStage::Material => (
                                "Material Stage",
                                "Open a Material (.ixmat) from the Content Browser or Asset Registry to edit it here.",
                            ),
                            EditorStage::Vfx => (
                                "VFX Stage (Effekseer + Ribbon Trails)",
                                "Assign an Effekseer (.efkefc / .efk / .ixvfx) asset on a VfxEffect component, tune GPU Particle Systems, or attach weapon TrailRenderer ribbons.",
                            ),
                            EditorStage::Animation => (
                                "Animation Stage",
                                "Open an Animation, Montage, Animator, or BlendSpace from the Content Browser or Asset Registry.",
                            ),
                            _ => (
                                active_stage.label(),
                                "Open an asset from the Content Browser or Asset Registry to begin.",
                            ),
                        };
                        div()
                            .size_full()
                            .flex()
                            .flex_col()
                            .items_center()
                            .justify_center()
                            .gap_2()
                            .bg(c(BG))
                            .child(lucide_icon(
                                active_stage.icon(),
                                28.0,
                                active_stage.accent_color(),
                            ))
                            .child(
                                div()
                                    .text_size(font_md())
                                    .font_weight(gpui::FontWeight::SEMIBOLD)
                                    .text_color(c(TEXT))
                                    .child(title),
                            )
                            .child(
                                div()
                                    .max_w(px(420.0))
                                    .text_size(font_xs())
                                    .text_color(c(TEXT_MUTED))
                                    .child(hint),
                            )
                            .into_any_element()
                    });

                let gb_map = self.group_bounds.clone();
                let drop_preview = self
                    .active_tab_drag
                    .as_ref()
                    .filter(|d| d.dragging)
                    .and_then(|d| d.hover_target)
                    .and_then(|target| match target {
                        DockDropTarget::Group(gid, zone) if gid == group_id => {
                            Some(render_drop_zone_preview(zone))
                        }
                        _ => None,
                    });

                div()
                    .relative()
                    .size_full()
                    .when(!is_sidebar, |d| {
                        d.rounded(px(RADIUS_MD))
                            .border_1()
                            .border_color(c(BORDER_SUBTLE))
                    })
                    .bg(c(PANEL_BG))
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
                                .px_2()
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
                                    let sb_ctx_tab = sb_ctx_menu.clone();

                                    div()
                                        .id(("dock-tab", (group_id as usize) * 1024 + t_idx))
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
                                                match owner {
                                                    DockTreeOwner::Center => {
                                                        this.active_workspace_mut()
                                                            .root
                                                            .set_active_tab(group_id, t_idx);
                                                    }
                                                    DockTreeOwner::Sidebar(edge) => {
                                                        this.active_workspace_mut()
                                                            .sidebars
                                                            .edge_mut(edge)
                                                            .set_active_tab(group_id, t_idx);
                                                    }
                                                }
                                                if let PanelId::AssetEditor(h) = panel {
                                                    *this.inspector_target.borrow_mut() =
                                                        InspectorTarget::AssetEditor(h);
                                                }
                                                this.active_tab_drag = Some(ActiveTabDrag {
                                                    panel,
                                                    start_pos: ev.position,
                                                    dragging: false,
                                                    hover_target: None,
                                                });
                                                cx.notify();
                                            }),
                                        )
                                        .on_mouse_down(
                                            MouseButton::Right,
                                            {
                                                let ws_f = ws_float_ctx.clone();
                                                let ov_f = ov_tab_ctx.clone();
                                                let allow_float = total_panel_count > 1;
                                                move |ev: &MouseDownEvent, win, cx| {
                                                    cx.stop_propagation();
                                                    if let (Some(edge), Some(cb)) =
                                                        (sidebar_edge, sb_ctx_tab.as_ref())
                                                    {
                                                        cb(panel, edge, ev.position, win, cx);
                                                        return;
                                                    }
                                                    let right_pos = ev.position;
                                                    let ws_f2 = ws_f.clone();
                                                    let ws_c2 = ws_f.clone();
                                                    let mut items = Vec::new();
                                                    if allow_float {
                                                        let ws_l = ws_f.clone();
                                                        let ws_r = ws_f.clone();
                                                        let ws_b = ws_f.clone();
                                                        items.push(
                                                            MenuItem::submenu(
                                                                "Move to Sidebar",
                                                                vec![
                                                                    MenuItem::action("Left Sidebar", move |_, cx| {
                                                                        ws_l.update(cx, |this, cx| {
                                                                            this.active_workspace_mut().move_panel_to_sidebar(panel, SidebarEdge::Left);
                                                                            cx.notify();
                                                                        });
                                                                    }),
                                                                    MenuItem::action("Right Sidebar", move |_, cx| {
                                                                        ws_r.update(cx, |this, cx| {
                                                                            this.active_workspace_mut().move_panel_to_sidebar(panel, SidebarEdge::Right);
                                                                            cx.notify();
                                                                        });
                                                                    }),
                                                                    MenuItem::action("Bottom Sidebar", move |_, cx| {
                                                                        ws_b.update(cx, |this, cx| {
                                                                            this.active_workspace_mut().move_panel_to_sidebar(panel, SidebarEdge::Bottom);
                                                                            cx.notify();
                                                                        });
                                                                    }),
                                                                ],
                                                            )
                                                            .with_icon(Icon::PanelLeft, None),
                                                        );
                                                    }
                                                    items.push(
                                                        MenuItem::action("Float Window", move |win, cx| {
                                                            ws_f2.update(cx, |this, cx| {
                                                                this.float_panel(panel, Some(right_pos), win, cx);
                                                            });
                                                        })
                                                        .with_icon(Icon::ExternalLink, None)
                                                        .enabled(allow_float),
                                                    );
                                                    if can_close {
                                                        items.push(
                                                            MenuItem::action("Close Tab", move |_, cx| {
                                                                ws_c2.update(cx, |this, cx| {
                                                                    if let PanelId::AssetEditor(h) = panel {
                                                                        let dirty = this
                                                                            .asset_editors
                                                                            .borrow()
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
                                                                });
                                                            })
                                                            .with_icon(Icon::X, None),
                                                        );
                                                    }
                                                    ov_f.borrow_mut().open_context_menu(ev.position, items);
                                                    cx.refresh_windows();
                                                }
                                            },
                                        )
                                        .child(lucide_icon(
                                            panel.icon(),
                                            11.0,
                                            if is_act { TEXT } else { TEXT_MUTED },
                                        ))
                                        .child(match panel {
                                            PanelId::AssetEditor(h) => {
                                                if let Some(ed) = self.asset_editors.borrow().get(&h) {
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
                                        .when(can_close && !is_sidebar, |tab_d| {
                                            tab_d.child(
                                                div()
                                                    .id((
                                                        "dock-tab-x",
                                                        (group_id as usize) * 1024 + t_idx,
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
                                                                    .borrow()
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
                                }))
                                .child(
                                    div()
                                        .ml_auto()
                                        .flex()
                                        .items_center()
                                        .gap_0p5()
                                        .when_some(
                                            active_panel.filter(|_| allow_float_btn),
                                            |row, ap| {
                                                row.child(
                                                    icon_button(
                                                        ("dock-float", group_id as usize),
                                                        Icon::ExternalLink,
                                                        false,
                                                        18.0,
                                                    )
                                                    .on_click(cx.listener(
                                                        move |this, ev: &gpui::ClickEvent, win, cx| {
                                                            this.float_panel(
                                                                ap,
                                                                Some(ev.position()),
                                                                win,
                                                                cx,
                                                            );
                                                        },
                                                    ))
                                                    .with_tooltip(
                                                        format!("dock-float-tip-{group_id}"),
                                                        "Pop Out Active Tab as Floating Window",
                                                    ),
                                                )
                                            },
                                        )
                                        .when_some(
                                            sidebar_edge.filter(|_| is_top_right).zip(sb_pin_cb),
                                            |row, (edge, on_pin)| {
                                                row.child(
                                                    icon_button(
                                                        ("sb-hdr-pin", group_id as usize),
                                                        if sidebar_pinned {
                                                            Icon::Pin
                                                        } else {
                                                            Icon::PinOff
                                                        },
                                                        !sidebar_pinned,
                                                        18.0,
                                                    )
                                                    .on_click(move |_, win, cx| {
                                                        on_pin(edge, win, cx);
                                                    })
                                                    .with_tooltip(
                                                        format!("sb-hdr-pin-tip-{group_id}"),
                                                        if sidebar_pinned {
                                                            "Unpin Sidebar (Auto-Hide Flyout)"
                                                        } else {
                                                            "Pin Sidebar Open"
                                                        },
                                                    ),
                                                )
                                            },
                                        )
                                        .when_some(
                                            sidebar_edge.filter(|_| is_top_right).zip(sb_col_cb),
                                            |row, (edge, on_col)| {
                                                row.child(
                                                    icon_button(
                                                        ("sb-hdr-col", group_id as usize),
                                                        match edge {
                                                            SidebarEdge::Left => Icon::ChevronLeft,
                                                            SidebarEdge::Right => {
                                                                Icon::ChevronRight
                                                            }
                                                            SidebarEdge::Bottom => {
                                                                Icon::ChevronDown
                                                            }
                                                        },
                                                        false,
                                                        18.0,
                                                    )
                                                    .on_click(move |_, win, cx| {
                                                        on_col(edge, win, cx);
                                                    })
                                                    .with_tooltip(
                                                        format!("sb-hdr-col-tip-{group_id}"),
                                                        "Collapse Sidebar",
                                                    ),
                                                )
                                            },
                                        ),
                                ),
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
        crate::ui::tooltip::begin_workspace_paint();
        if !self.closing && !self.next_frame_scheduled {
            self.next_frame_scheduled = true;
            let weak = cx.entity().downgrade();
            window.on_next_frame(move |window, cx| {
                let _ = weak.update(cx, |this, cx| this.tick_frame(window, cx));
            });
        }
        self.modal_blocking.set(self.is_modal_active());

        let mut open_panels = Vec::new();
        {
            let ws = self.active_workspace();
            ws.root.collect_panels(&mut open_panels);
            ws.sidebars.collect_panels(&mut open_panels);
        }
        for fp in self.floating_windows.keys().copied() {
            if !open_panels.contains(&fp) {
                open_panels.push(fp);
            }
        }
        let mut live_group_ids = Vec::new();
        {
            let ws = self.active_workspace();
            ws.root.collect_group_ids(&mut live_group_ids);
            ws.sidebars.collect_group_ids(&mut live_group_ids);
        }
        self.group_bounds
            .borrow_mut()
            .retain(|gid, _| live_group_ids.contains(gid));
        self.sidebar_bounds.borrow_mut().clear();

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
                prefab_isolation: self.cached_prefab_isolation.clone(),
            }
        };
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
            window.is_maximized(),
            dispatch,
            cx,
        );
        let root_node = self.active_workspace().root.clone();
        let dock_el = self.render_dock_node(
            DockTreeOwner::Center,
            &root_node,
            Vec::new(),
            false,
            true,
            None,
            window,
            cx,
        );
        let status_bar_el = cached_status_bar_view(&self.status_bar_panel);
        self.has_floating_windows
            .set(!self.floating_windows.is_empty());
        let overlay_el = self
            .overlay_layer
            .clone()
            .cached(StyleRefinement::default().absolute().inset_0());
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
            &self.overlay,
            &self.asset_importer_state,
            Rc::new(move |cx| {
                if let Some(ws) = ws_weak_imp.upgrade() {
                    ws.update(cx, |this, cx| this.rescan_all_content_browsers(cx));
                }
            }),
            window,
            cx,
        );
        let pending_asset_modal = self.pending_close_asset.map(|ah| {
            let asset_name = self
                .asset_editors
                .borrow()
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
                                    ui_button(
                                        "dirty-close-cancel",
                                        "Cancel",
                                        ButtonVariant::Ghost,
                                        ButtonSize::Sm,
                                        None,
                                    )
                                    .on_click(cx.listener(
                                        |this, _, _, cx| {
                                            this.pending_close_asset = None;
                                            cx.notify();
                                        },
                                    )),
                                )
                                .child(
                                    ui_button(
                                        "dirty-close-discard",
                                        "Discard",
                                        ButtonVariant::Destructive,
                                        ButtonSize::Sm,
                                        None,
                                    )
                                    .on_click(cx.listener(
                                        move |this, _, _, cx| {
                                            this.close_asset_editor_tab(ah, false, cx);
                                        },
                                    )),
                                )
                                .child(
                                    ui_button(
                                        "dirty-close-save",
                                        "Save & Close",
                                        ButtonVariant::Primary,
                                        ButtonSize::Sm,
                                        None,
                                    )
                                    .on_click(cx.listener(
                                        move |this, _, _, cx| {
                                            this.close_asset_editor_tab(ah, true, cx);
                                        },
                                    )),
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
                eng.inject_key(
                    0x4000_00E0_u32 as i32,
                    ev.modifiers.control,
                    mod_mask,
                    false,
                );
                eng.inject_key(0x4000_00E2_u32 as i32, ev.modifiers.alt, mod_mask, false);
            }))
            .on_mouse_down(
                MouseButton::Left,
                cx.listener(|this, _, _, cx| {
                    if crate::ui::tooltip::clear_tooltip() {
                        notify_overlay_views(cx);
                    }
                    // Clicking outside the Game Viewport releases gameplay input focus.
                    if this.active_vp_focus.get() == ActiveViewportFocus::Game {
                        this.active_vp_focus.set(ActiveViewportFocus::None);
                        this.engine.borrow().set_gameplay_input_enabled(false);
                        this.game_viewport_panel.update(cx, |gv, cx| {
                            gv.set_gameplay_focused(false);
                            cx.notify();
                        });
                    }
                    let _ = commit_global_numeric_edit(cx);
                    let insp_list: Vec<_> = this.inspectors.values().cloned().collect();
                    for insp in insp_list {
                        insp.update(cx, |ip, cx| {
                            let _ = ip.commit_numeric_edit(cx);
                        });
                    }
                }),
            )
            .on_mouse_down(
                MouseButton::Right,
                cx.listener(|_, _, _, cx| {
                    if crate::ui::tooltip::clear_tooltip() {
                        notify_overlay_views(cx);
                    }
                }),
            )
            .on_mouse_down(
                MouseButton::Middle,
                cx.listener(|_, _, _, cx| {
                    if crate::ui::tooltip::clear_tooltip() {
                        notify_overlay_views(cx);
                    }
                }),
            )
            .on_scroll(cx.listener(|_, _, _, cx| {
                if crate::ui::tooltip::clear_tooltip() {
                    notify_overlay_views(cx);
                }
            }))
            .on_mouse_move(cx.listener(|this, ev: &MouseMoveEvent, _, cx| {
                if crate::ui::tooltip::clear_tooltip_if_outside(ev.position) {
                    notify_overlay_views(cx);
                }
                if crate::ui::canvases::anim_timeline::handle_global_timeline_mouse_move(ev, cx) {
                    return;
                }
                if handle_global_numeric_mouse_move(ev, cx) {
                    return;
                }
                if handle_global_scrollbar_mouse_move(ev.position, cx) {
                    return;
                }
                // 1. Forward numeric scrubbing to InspectorPanel instances
                let insp_list: Vec<_> = this
                    .inspectors
                    .values()
                    .filter(|insp| insp.read(cx).is_scrubbing())
                    .cloned()
                    .collect();
                for insp in insp_list {
                    insp.update(cx, |ip, cx| ip.handle_root_mouse_move(ev, cx));
                }

                // 2. Drive active sidebar splitter resize
                if let Some((edge, last_pos)) = this.active_sidebar_resize.as_mut() {
                    let cur = if *edge == SidebarEdge::Bottom {
                        f32::from(ev.position.y)
                    } else {
                        f32::from(ev.position.x)
                    };
                    let raw_delta = cur - *last_pos;
                    *last_pos = cur;
                    let signed_delta = match *edge {
                        SidebarEdge::Left => raw_delta,
                        SidebarEdge::Right => -raw_delta,
                        SidebarEdge::Bottom => -raw_delta,
                    };
                    if signed_delta.abs() > 0.25 {
                        let e = *edge;
                        this.active_workspace_mut()
                            .sidebars
                            .edge_mut(e)
                            .resize_by(e, signed_delta);
                        cx.notify();
                    }
                }

                // 3. Drive active dock splitter drag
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
                        let owner = drag.owner;
                        let path = drag.path.clone();
                        let s_idx = drag.splitter_idx;
                        match owner {
                            DockTreeOwner::Center => {
                                this.active_workspace_mut()
                                    .root
                                    .adjust_split(&path, s_idx, delta_w);
                            }
                            DockTreeOwner::Sidebar(edge) => {
                                this.active_workspace_mut()
                                    .sidebars
                                    .edge_mut(edge)
                                    .adjust_split(&path, s_idx, delta_w);
                            }
                        }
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
                        let hover = find_dock_hover(
                            &this.dock_root_bounds.borrow(),
                            &this.sidebar_bounds.borrow(),
                            &this.group_bounds.borrow(),
                            ev.position,
                        );
                        tdrag.hover_target = hover;
                        this.overlay.borrow_mut().drag_ghost = Some(DragGhostState {
                            position: ev.position,
                            icon: tdrag.panel.icon(),
                            label: tdrag.panel.title(),
                            count: 1,
                            asset_paths: Vec::new(),
                            asset_path: None,
                        });
                        this.active_tab_drag = Some(tdrag);
                        notify_overlay_views(cx);
                        cx.notify();
                    } else {
                        this.active_tab_drag = Some(tdrag);
                    }
                }
                if let Some(ghost) = this.overlay.borrow_mut().drag_ghost.as_mut() {
                    if ghost.asset_path.is_some() {
                        ghost.position = ev.position;
                        notify_overlay_views(cx);
                    }
                }
            }))
            .on_mouse_up(
                MouseButton::Left,
                cx.listener(|this, _, window, cx| {
                    let _ = crate::ui::canvases::anim_timeline::handle_global_timeline_mouse_up(cx);
                    let _ = handle_global_numeric_mouse_up(window, cx);
                    let _ = handle_global_scrollbar_mouse_up(cx);
                    let cleared_asset_drag = {
                        let mut ov = this.overlay.borrow_mut();
                        if ov
                            .drag_ghost
                            .as_ref()
                            .is_some_and(|g| g.asset_path.is_some())
                        {
                            ov.drag_ghost = None;
                            true
                        } else {
                            false
                        }
                    };
                    if cleared_asset_drag {
                        notify_asset_drag_targets(cx);
                    }
                    let insp_list: Vec<_> = this.inspectors.values().cloned().collect();
                    for insp in insp_list {
                        insp.update(cx, |ip, cx| {
                            ip.handle_root_mouse_up(window, cx);
                        });
                    }

                    if this.active_sidebar_resize.take().is_some() {
                        this.viewport_panel
                            .update(cx, |vp, _| vp.is_dragging_splitter = false);
                        cx.notify();
                    }
                    if this.active_splitter_drag.take().is_some() {
                        this.viewport_panel
                            .update(cx, |vp, _| vp.is_dragging_splitter = false);
                        cx.notify();
                    }

                    if let Some(tdrag) = this.active_tab_drag.take() {
                        this.overlay.borrow_mut().drag_ghost = None;
                        notify_overlay_views(cx);
                        if tdrag.dragging {
                            match tdrag.hover_target {
                                Some(DockDropTarget::Sidebar(edge)) => {
                                    let panel = tdrag.panel;
                                    this.active_workspace_mut()
                                        .move_panel_to_sidebar(panel, edge);
                                }
                                Some(DockDropTarget::Group(target_gid, zone)) => {
                                    let panel = tdrag.panel;
                                    this.active_workspace_mut()
                                        .move_panel_to_group(panel, target_gid, zone);
                                }
                                Some(DockDropTarget::Root(zone)) => {
                                    let panel = tdrag.panel;
                                    let ws = this.active_workspace_mut();
                                    let mut next_gid = ws.root.max_group_id() + 1;
                                    ws.move_panel_to_center_root(panel, zone, &mut next_gid);
                                }
                                None if this.active_workspace().root.panel_count() > 1
                                    || this
                                        .active_workspace()
                                        .sidebars
                                        .contains_panel(tdrag.panel) =>
                                {
                                    this.float_panel(tdrag.panel, None, window, cx);
                                }
                                _ => {}
                            }
                        }
                        cx.notify();
                    }
                }),
            )
            .child(menu_bar_el)
            .child({
                let root_drop_preview = self
                    .active_tab_drag
                    .as_ref()
                    .filter(|d| d.dragging)
                    .and_then(|d| match d.hover_target {
                        Some(DockDropTarget::Root(zone)) => Some(render_root_drop_preview(zone)),
                        _ => None,
                    });
                let rb = self.dock_root_bounds.clone();

                let sidebars = self.active_workspace().sidebars.clone();
                let active_stage = self.layout.active_stage;
                let rail_side = self.layout.stage_rail_side;
                let is_dragging_tab = self.active_tab_drag.as_ref().is_some_and(|d| d.dragging);
                let hovered_sidebar_drop = self
                    .active_tab_drag
                    .as_ref()
                    .filter(|d| d.dragging)
                    .and_then(|d| match d.hover_target {
                        Some(DockDropTarget::Sidebar(e)) => Some(e),
                        _ => None,
                    });
                let resizing_edge = self.active_sidebar_resize.map(|(e, _)| e);

                let ws_w1 = cx.entity().downgrade();
                let ws_w2 = cx.entity().downgrade();
                let ws_w3 = cx.entity().downgrade();
                let ws_w4 = cx.entity().downgrade();
                let ws_w5 = cx.entity().downgrade();
                let ws_w6 = cx.entity().downgrade();
                let ws_w7 = cx.entity().downgrade();
                let ws_w8 = cx.entity().downgrade();
                let ov_sb_ctx = self.overlay.clone();
                let sb_callbacks = SidebarCallbacks {
                    on_click_strip_tab: Rc::new(move |edge, idx, _, cx| {
                        let _ = ws_w1.update(cx, |this, cx| {
                            this.active_workspace_mut()
                                .sidebars
                                .edge_mut(edge)
                                .click_strip_tab(idx);
                            cx.notify();
                        });
                    }),
                    on_toggle_pin: Rc::new(move |edge, _, cx| {
                        let _ = ws_w2.update(cx, |this, cx| {
                            this.active_workspace_mut()
                                .sidebars
                                .edge_mut(edge)
                                .toggle_pin();
                            cx.notify();
                        });
                    }),
                    on_toggle_collapse: Rc::new(move |edge, _, cx| {
                        let _ = ws_w3.update(cx, |this, cx| {
                            this.active_workspace_mut()
                                .sidebars
                                .edge_mut(edge)
                                .toggle_collapse();
                            cx.notify();
                        });
                    }),
                    on_close_flyout: Rc::new(move |_, cx| {
                        let _ = ws_w4.update(cx, |this, cx| {
                            this.active_workspace_mut().sidebars.close_all_flyouts();
                            cx.notify();
                        });
                    }),
                    on_start_resize: Rc::new(move |edge, start_pos, _, cx| {
                        let _ = ws_w5.update(cx, |this, cx| {
                            this.active_sidebar_resize = Some((edge, start_pos));
                            this.viewport_panel
                                .update(cx, |vp, _| vp.is_dragging_splitter = true);
                        });
                    }),
                    on_float_panel: Some(Rc::new(move |panel, win, cx| {
                        let _ = ws_w6.update(cx, |this, cx| {
                            this.float_panel(panel, None, win, cx);
                        });
                    })),
                    on_start_drag_panel: Some(Rc::new(move |panel, start_pos, _, cx| {
                        let _ = ws_w7.update(cx, |this, _| {
                            this.active_tab_drag = Some(ActiveTabDrag {
                                panel,
                                start_pos,
                                dragging: false,
                                hover_target: None,
                            });
                        });
                    })),
                    on_tab_context_menu: Some(Rc::new(move |panel, edge, pos, _, cx| {
                        let w_l = ws_w8.clone();
                        let w_r = ws_w8.clone();
                        let w_b = ws_w8.clone();
                        let w_f = ws_w8.clone();
                        let w_c = ws_w8.clone();
                        let mut items = vec![
                            MenuItem::action("Move to Left Sidebar", move |_, cx| {
                                let _ = w_l.update(cx, |this, cx| {
                                    this.active_workspace_mut()
                                        .move_panel_to_sidebar(panel, SidebarEdge::Left);
                                    cx.notify();
                                });
                            })
                            .enabled(edge != SidebarEdge::Left),
                            MenuItem::action("Move to Right Sidebar", move |_, cx| {
                                let _ = w_r.update(cx, |this, cx| {
                                    this.active_workspace_mut()
                                        .move_panel_to_sidebar(panel, SidebarEdge::Right);
                                    cx.notify();
                                });
                            })
                            .enabled(edge != SidebarEdge::Right),
                            MenuItem::action("Move to Bottom Sidebar", move |_, cx| {
                                let _ = w_b.update(cx, |this, cx| {
                                    this.active_workspace_mut()
                                        .move_panel_to_sidebar(panel, SidebarEdge::Bottom);
                                    cx.notify();
                                });
                            })
                            .enabled(edge != SidebarEdge::Bottom),
                            MenuItem::Separator,
                            MenuItem::action("Float Window", move |win, cx| {
                                let _ = w_f.update(cx, |this, cx| {
                                    this.float_panel(panel, Some(pos), win, cx);
                                });
                            })
                            .with_icon(Icon::ExternalLink, None),
                        ];
                        if panel.can_close() {
                            items.push(
                                MenuItem::action("Close Panel", move |_, cx| {
                                    let _ = w_c.update(cx, |this, cx| {
                                        this.active_workspace_mut().sidebars.remove_panel(panel);
                                        cx.notify();
                                    });
                                })
                                .with_icon(Icon::X, None),
                            );
                        }
                        ov_sb_ctx.borrow_mut().open_context_menu(pos, items);
                        notify_overlay_views(cx);
                    })),
                };

                let ws_stage = cx.entity().downgrade();
                let ws_flip = cx.entity().downgrade();
                let stage_rail_el = render_stage_rail(
                    active_stage,
                    rail_side,
                    move |stage, _, cx| {
                        let _ = ws_stage.update(cx, |this, cx| {
                            this.switch_stage(stage, cx);
                        });
                    },
                    move |_, cx| {
                        let _ = ws_flip.update(cx, |this, cx| {
                            this.layout.stage_rail_side = this.layout.stage_rail_side.toggled();
                            cx.notify();
                        });
                    },
                );

                let left_body = sidebars
                    .left
                    .dock_node()
                    .cloned()
                    .map(|dn| {
                        self.render_dock_node(
                            DockTreeOwner::Sidebar(SidebarEdge::Left),
                            &dn,
                            Vec::new(),
                            true,
                            sidebars.left.pinned,
                            Some(&sb_callbacks),
                            window,
                            cx,
                        )
                    })
                    .unwrap_or_else(|| div().into_any_element());
                let right_body = sidebars
                    .right
                    .dock_node()
                    .cloned()
                    .map(|dn| {
                        self.render_dock_node(
                            DockTreeOwner::Sidebar(SidebarEdge::Right),
                            &dn,
                            Vec::new(),
                            true,
                            sidebars.right.pinned,
                            Some(&sb_callbacks),
                            window,
                            cx,
                        )
                    })
                    .unwrap_or_else(|| div().into_any_element());
                let bottom_body = sidebars
                    .bottom
                    .dock_node()
                    .cloned()
                    .map(|dn| {
                        self.render_dock_node(
                            DockTreeOwner::Sidebar(SidebarEdge::Bottom),
                            &dn,
                            Vec::new(),
                            true,
                            sidebars.bottom.pinned,
                            Some(&sb_callbacks),
                            window,
                            cx,
                        )
                    })
                    .unwrap_or_else(|| div().into_any_element());

                let flyout_el = sidebars.active_flyout_edge().and_then(|edge| {
                    let st = sidebars.edge(edge);
                    let dn = st.dock_node()?.clone();
                    let body = self.render_dock_node(
                        DockTreeOwner::Sidebar(edge),
                        &dn,
                        Vec::new(),
                        true,
                        st.pinned,
                        Some(&sb_callbacks),
                        window,
                        cx,
                    );
                    Some(render_sidebar_flyout(edge, st, body, &sb_callbacks))
                });

                let sb_bounds_l = self.sidebar_bounds.clone();
                let sb_bounds_r = self.sidebar_bounds.clone();
                let sb_bounds_b = self.sidebar_bounds.clone();
                let bottom_hovered = hovered_sidebar_drop == Some(SidebarEdge::Bottom);
                let left_hovered = hovered_sidebar_drop == Some(SidebarEdge::Left);
                let right_hovered = hovered_sidebar_drop == Some(SidebarEdge::Right);

                let center_area = div()
                    .relative()
                    .flex_1()
                    .min_w_0()
                    .min_h_0()
                    .flex()
                    .flex_col()
                    .child(
                        div()
                            .relative()
                            .flex_1()
                            .min_h_0()
                            .min_w_0()
                            .p_1()
                            .child(
                                canvas(
                                    |_, _, _| {},
                                    move |bounds, _, _, _| {
                                        *rb.borrow_mut() = bounds;
                                    },
                                )
                                .absolute()
                                .inset_0(),
                            )
                            .child(dock_el)
                            .when_some(root_drop_preview, |d, preview| d.child(preview)),
                    )
                    .when(!sidebars.bottom.panels.is_empty(), |col| {
                        col.child(
                            div()
                                .relative()
                                .w_full()
                                .flex_shrink_0()
                                .flex()
                                .flex_col()
                                .child(
                                    canvas(
                                        |_, _, _| {},
                                        move |bounds, _, _, _| {
                                            sb_bounds_b
                                                .borrow_mut()
                                                .insert(SidebarEdge::Bottom, bounds);
                                        },
                                    )
                                    .absolute()
                                    .inset_0(),
                                )
                                .child(render_pinned_sidebar(
                                    SidebarEdge::Bottom,
                                    &sidebars.bottom,
                                    bottom_body,
                                    resizing_edge == Some(SidebarEdge::Bottom),
                                    bottom_hovered,
                                    &sb_callbacks,
                                ))
                                .child(render_sidebar_strip(
                                    SidebarEdge::Bottom,
                                    &sidebars.bottom,
                                    bottom_hovered,
                                    &sb_callbacks,
                                )),
                        )
                    })
                    .when(sidebars.bottom.panels.is_empty() && is_dragging_tab, |col| {
                        let sb_b_empty = self.sidebar_bounds.clone();
                        col.child(
                            div()
                                .relative()
                                .w_full()
                                .flex_shrink_0()
                                .child(
                                    canvas(
                                        |_, _, _| {},
                                        move |bounds, _, _, _| {
                                            sb_b_empty
                                                .borrow_mut()
                                                .insert(SidebarEdge::Bottom, bounds);
                                        },
                                    )
                                    .absolute()
                                    .inset_0(),
                                )
                                .child(render_empty_sidebar_drop_zone(
                                    SidebarEdge::Bottom,
                                    bottom_hovered,
                                )),
                        )
                    })
                    .when_some(flyout_el, |col, fl| col.child(fl));

                let mut stage_rail_opt = Some(stage_rail_el);
                div()
                    .flex_1()
                    .min_h_0()
                    .min_w_0()
                    .flex()
                    .flex_row()
                    .when(rail_side == StageRailSide::Left, |row| {
                        row.when_some(stage_rail_opt.take(), |r, el| r.child(el))
                    })
                    .when(!sidebars.left.panels.is_empty(), |row| {
                        row.child(
                            div()
                                .relative()
                                .h_full()
                                .flex_shrink_0()
                                .flex()
                                .flex_row()
                                .child(
                                    canvas(
                                        |_, _, _| {},
                                        move |bounds, _, _, _| {
                                            sb_bounds_l
                                                .borrow_mut()
                                                .insert(SidebarEdge::Left, bounds);
                                        },
                                    )
                                    .absolute()
                                    .inset_0(),
                                )
                                .child(render_sidebar_strip(
                                    SidebarEdge::Left,
                                    &sidebars.left,
                                    left_hovered,
                                    &sb_callbacks,
                                ))
                                .child(render_pinned_sidebar(
                                    SidebarEdge::Left,
                                    &sidebars.left,
                                    left_body,
                                    resizing_edge == Some(SidebarEdge::Left),
                                    left_hovered,
                                    &sb_callbacks,
                                )),
                        )
                    })
                    .when(sidebars.left.panels.is_empty() && is_dragging_tab, |row| {
                        let sb_l_empty = self.sidebar_bounds.clone();
                        row.child(
                            div()
                                .relative()
                                .h_full()
                                .flex_shrink_0()
                                .child(
                                    canvas(
                                        |_, _, _| {},
                                        move |bounds, _, _, _| {
                                            sb_l_empty
                                                .borrow_mut()
                                                .insert(SidebarEdge::Left, bounds);
                                        },
                                    )
                                    .absolute()
                                    .inset_0(),
                                )
                                .child(render_empty_sidebar_drop_zone(
                                    SidebarEdge::Left,
                                    left_hovered,
                                )),
                        )
                    })
                    .child(center_area)
                    .when(!sidebars.right.panels.is_empty(), |row| {
                        row.child(
                            div()
                                .relative()
                                .h_full()
                                .flex_shrink_0()
                                .flex()
                                .flex_row()
                                .child(
                                    canvas(
                                        |_, _, _| {},
                                        move |bounds, _, _, _| {
                                            sb_bounds_r
                                                .borrow_mut()
                                                .insert(SidebarEdge::Right, bounds);
                                        },
                                    )
                                    .absolute()
                                    .inset_0(),
                                )
                                .child(render_pinned_sidebar(
                                    SidebarEdge::Right,
                                    &sidebars.right,
                                    right_body,
                                    resizing_edge == Some(SidebarEdge::Right),
                                    right_hovered,
                                    &sb_callbacks,
                                ))
                                .child(render_sidebar_strip(
                                    SidebarEdge::Right,
                                    &sidebars.right,
                                    right_hovered,
                                    &sb_callbacks,
                                )),
                        )
                    })
                    .when(sidebars.right.panels.is_empty() && is_dragging_tab, |row| {
                        let sb_r_empty = self.sidebar_bounds.clone();
                        row.child(
                            div()
                                .relative()
                                .h_full()
                                .flex_shrink_0()
                                .child(
                                    canvas(
                                        |_, _, _| {},
                                        move |bounds, _, _, _| {
                                            sb_r_empty
                                                .borrow_mut()
                                                .insert(SidebarEdge::Right, bounds);
                                        },
                                    )
                                    .absolute()
                                    .inset_0(),
                                )
                                .child(render_empty_sidebar_drop_zone(
                                    SidebarEdge::Right,
                                    right_hovered,
                                )),
                        )
                    })
                    .when(rail_side == StageRailSide::Right, |row| {
                        row.when_some(stage_rail_opt.take(), |r, el| r.child(el))
                    })
            })
            .child(status_bar_el)
            .when_some(project_settings_el, |this, el| this.child(el))
            .when_some(asset_importer_el, |this, el| this.child(el))
            .when_some(pending_asset_modal, |this, el| this.child(el))
            .child(overlay_el)
    }
}

impl Drop for EditorWorkspace {
    fn drop(&mut self) {
        unregister_editor_view(EditorViewKind::Workspace, self.entity_id);
    }
}

fn find_dock_hover(
    root_bounds: &Bounds<Pixels>,
    sidebar_bounds: &HashMap<SidebarEdge, Bounds<Pixels>>,
    groups: &HashMap<u64, Bounds<Pixels>>,
    pos: Point<Pixels>,
) -> Option<DockDropTarget> {
    if root_bounds.contains(&pos) {
        let rw = f32::from(root_bounds.size.width).max(1.0);
        let rh = f32::from(root_bounds.size.height).max(1.0);
        let lx = f32::from(pos.x - root_bounds.origin.x);
        let ly = f32::from(pos.y - root_bounds.origin.y);
        let edge = 20.0_f32;
        if lx <= edge {
            return Some(DockDropTarget::Root(DockDropZone::Left));
        }
        if lx >= rw - edge {
            return Some(DockDropTarget::Root(DockDropZone::Right));
        }
        if ly <= edge {
            return Some(DockDropTarget::Root(DockDropZone::Top));
        }
        if ly >= rh - edge {
            return Some(DockDropTarget::Root(DockDropZone::Bottom));
        }
    }

    // Closest-edge hit-testing across BOTH center groups and expanded sidebar panes
    // so dragging Inspector below Hierarchy or Console right of Content Browser splits accurately.
    for (&gid, bounds) in groups {
        if bounds.contains(&pos) {
            let w = f32::from(bounds.size.width).max(1.0);
            let h = f32::from(bounds.size.height).max(1.0);
            let nx = (f32::from(pos.x - bounds.origin.x) / w).clamp(0.0, 1.0);
            let ny = (f32::from(pos.y - bounds.origin.y) / h).clamp(0.0, 1.0);

            let d_left = nx;
            let d_right = 1.0 - nx;
            let d_top = ny;
            let d_bottom = 1.0 - ny;
            let min_d = d_left.min(d_right).min(d_top).min(d_bottom);

            let zone = if min_d <= 0.26 {
                if min_d == d_left {
                    DockDropZone::Left
                } else if min_d == d_right {
                    DockDropZone::Right
                } else if min_d == d_top {
                    DockDropZone::Top
                } else {
                    DockDropZone::Bottom
                }
            } else {
                DockDropZone::Center
            };
            return Some(DockDropTarget::Group(gid, zone));
        }
    }

    // Fallback: collapsed sidebar strips and empty-edge drop zones.
    for edge in [SidebarEdge::Left, SidebarEdge::Right, SidebarEdge::Bottom] {
        if let Some(bounds) = sidebar_bounds.get(&edge) {
            if bounds.contains(&pos) {
                return Some(DockDropTarget::Sidebar(edge));
            }
        }
    }
    None
}

fn render_root_drop_preview(zone: DockDropZone) -> AnyElement {
    let base = div()
        .absolute()
        .rounded(px(RADIUS_MD))
        .bg(ca(DROP_HIGHLIGHT))
        .border_2()
        .border_color(c(DROP_LINE));

    match zone {
        DockDropZone::Left => base.top_1().bottom_1().left_1().w(relative(0.22)),
        DockDropZone::Right => base.top_1().bottom_1().right_1().w(relative(0.22)),
        DockDropZone::Top => base.top_1().left_1().right_1().h(relative(0.24)),
        DockDropZone::Bottom => base.bottom_1().left_1().right_1().h(relative(0.24)),
        DockDropZone::Center => base.inset_1(),
    }
    .into_any_element()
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
