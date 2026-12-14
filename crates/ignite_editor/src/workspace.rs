use std::cell::RefCell;
use std::rc::Rc;
use std::time::Instant;

use gpui::{
    Context, Entity, IntoElement, KeyDownEvent, MouseButton, MouseDownEvent, MouseMoveEvent,
    MouseUpEvent, ParentElement, PathPromptOptions, Render, Styled, Window, WindowsSharedSurface,
    div, prelude::*, px,
};

use crate::engine::{
    EngineBridge, HierarchyNodeJson, count_entities_in_tree, find_entity_in_tree,
    get_or_init_engine,
};
use crate::panels::console::ConsolePanel;
use crate::panels::content_browser::ContentBrowserPanel;
use crate::panels::hierarchy::HierarchyPanel;
use crate::panels::inspector::{InspectorPanel, InspectorTarget};
use crate::panels::menu_bar::{
    DropdownContext, MenuCommand, TopMenu, render_menu_bar, render_menu_dropdown,
};
use crate::panels::viewport::ViewportPanel;
use crate::theme::{
    BG, BORDER, BORDER_STRONG, BTN_BG, BTN_HOVER, HEADER_BG, PANEL_HEADER_H, PRIMARY_BG,
    PRIMARY_FG, TEXT, TEXT_SECONDARY, c, font_xs,
};

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
enum BottomTab {
    ContentBrowser,
    Console,
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
enum DockSplitter {
    Left,
    Right,
    Bottom,
}

pub struct EditorWorkspace {
    engine: Rc<RefCell<EngineBridge>>,
    inspector_target: Rc<RefCell<InspectorTarget>>,
    hierarchy_panel: Entity<HierarchyPanel>,
    viewport_panel: Entity<ViewportPanel>,
    inspector_panel: Entity<InspectorPanel>,
    content_browser: Entity<ContentBrowserPanel>,
    console_panel: Entity<ConsolePanel>,
    shared_surface: Option<WindowsSharedSurface>,
    hierarchy_cache: Vec<HierarchyNodeJson>,
    last_tick: Instant,
    last_hierarchy_refresh: Instant,
    closing: bool,

    // Dock layout state
    left_width: f32,
    right_width: f32,
    bottom_height: f32,
    active_drag: Option<(DockSplitter, f32, f32)>, // (splitter, start_pos, start_size)
    show_hierarchy: bool,
    show_inspector: bool,
    show_bottom: bool,
    bottom_tab: BottomTab,
    open_menu: Option<TopMenu>,
}

impl EditorWorkspace {
    pub fn new(
        window: &mut Window,
        initial_project: Option<String>,
        cx: &mut Context<Self>,
    ) -> Self {
        let engine = get_or_init_engine(1280, 720);
        let inspector_target = Rc::new(RefCell::new(InspectorTarget::None));

        if let Some(proj_path) = initial_project {
            let opened = engine.borrow_mut().project_open(&proj_path);
            log::info!("Startup project '{}' opened={}", proj_path, opened);
        }

        let hierarchy_panel = cx.new(|_| HierarchyPanel::new(engine.clone(), inspector_target.clone()));
        let viewport_panel = cx.new(|cx| ViewportPanel::new(engine.clone(), cx));
        let inspector_panel = cx.new(|_| InspectorPanel::new(engine.clone(), inspector_target.clone()));
        let content_browser = cx.new(|_| ContentBrowserPanel::new(engine.clone(), inspector_target.clone()));
        let console_panel = cx.new(|_| ConsolePanel::new(engine.clone()));

        content_browser.update(cx, |cb, _| cb.sync_project_root());
        let hierarchy_cache = engine.borrow().scene_hierarchy();
        let entity_count = count_entities_in_tree(&hierarchy_cache);
        let cb_count = content_browser.read(cx).entry_count();
        log::info!(
            "Initial workspace state: {} entities in hierarchy, {} entries in Content Browser",
            entity_count,
            cb_count
        );

        let now = Instant::now();
        let workspace = Self {
            engine,
            inspector_target,
            hierarchy_panel,
            viewport_panel,
            inspector_panel,
            content_browser,
            console_panel,
            shared_surface: None,
            hierarchy_cache,
            last_tick: now,
            last_hierarchy_refresh: now,
            closing: false,
            left_width: 240.0,
            right_width: 290.0,
            bottom_height: 210.0,
            active_drag: None,
            show_hierarchy: true,
            show_inspector: true,
            show_bottom: true,
            bottom_tab: BottomTab::ContentBrowser,
            open_menu: None,
        };

        window.on_window_should_close(cx, {
            let view = cx.entity().downgrade();
            move |_window, cx| {
                // Only mark closing & quit GPUI's event loop here.
                // EngineBridge::shutdown() runs after application().run() returns,
                // preventing SDL_DestroyWindow from re-entering GPUI while App is borrowed.
                let _ = view.update(cx, |this, _| {
                    this.closing = true;
                });
                cx.quit();
                true
            }
        });

        workspace
    }

    fn tick_frame(&mut self, _window: &mut Window, cx: &mut Context<Self>) {
        if self.closing {
            return;
        }

        let now = Instant::now();
        let dt = (now - self.last_tick).as_secs_f32();
        self.last_tick = now;

        let (surface, ui_dirty, picked_entity) = self.engine.borrow_mut().tick(dt);
        if surface.is_some() {
            self.shared_surface = surface;
        }

        if let Some(uuid) = picked_entity {
            *self.inspector_target.borrow_mut() = if uuid == 0 {
                InspectorTarget::None
            } else {
                InspectorTarget::Entity(uuid)
            };
        }

        if now.duration_since(self.last_hierarchy_refresh).as_millis() >= 150 || ui_dirty {
            self.hierarchy_cache = self.engine.borrow().scene_hierarchy();
            self.last_hierarchy_refresh = now;
            self.content_browser
                .update(cx, |cb, _| cb.sync_project_root());
        }

        if ui_dirty {
            self.console_panel.update(cx, |_, cx| cx.notify());
            self.hierarchy_panel.update(cx, |_, cx| cx.notify());
            self.inspector_panel.update(cx, |_, cx| cx.notify());
        }

        cx.notify();
    }

    fn toggle_menu(&mut self, menu: TopMenu, _window: &mut Window, cx: &mut Context<Self>) {
        self.open_menu = if self.open_menu == Some(menu) {
            None
        } else {
            Some(menu)
        };
        cx.notify();
    }

    fn execute_menu_command(
        &mut self,
        cmd: MenuCommand,
        window: &mut Window,
        cx: &mut Context<Self>,
    ) {
        self.open_menu = None;
        match cmd {
            MenuCommand::NewScene => {
                self.engine.borrow_mut().scene_new();
                *self.inspector_target.borrow_mut() = InspectorTarget::None;
                self.hierarchy_cache = self.engine.borrow().scene_hierarchy();
            }
            MenuCommand::OpenScene => {
                let rx = cx.prompt_for_paths(PathPromptOptions {
                    files: true,
                    directories: false,
                    multiple: false,
                    prompt: Some("Open Scene (.ixscene)".into()),
                });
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
                if !self.engine.borrow().scene_save() {
                    self.execute_menu_command(MenuCommand::SaveSceneAs, window, cx);
                    return;
                }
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
                                ws.content_browser.update(cx, |cb, _| cb.sync_project_root());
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
                cx.spawn(async move |this, cx| match rx.await {
                    Ok(Ok(Some(paths))) => {
                        if let Some(path) = paths.into_iter().next() {
                            let _ = this.update(cx, |ws, cx| {
                                let path_str = path.to_string_lossy().into_owned();
                                let ok = ws.engine.borrow_mut().project_open(&path_str);
                                log::info!("Open project '{}' -> {}", path_str, ok);
                                *ws.inspector_target.borrow_mut() = InspectorTarget::None;
                                ws.content_browser.update(cx, |cb, _| cb.sync_project_root());
                                ws.hierarchy_cache = ws.engine.borrow().scene_hierarchy();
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
                self.engine.borrow().project_save();
            }
            MenuCommand::CloseProject => {
                self.engine.borrow_mut().project_close();
                *self.inspector_target.borrow_mut() = InspectorTarget::None;
                self.content_browser.update(cx, |cb, _| cb.sync_project_root());
                self.hierarchy_cache.clear();
            }
            MenuCommand::Exit => {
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
            MenuCommand::ToggleVsync => {
                let next = !self.engine.borrow().is_vsync();
                self.engine.borrow().set_vsync(next);
            }
            MenuCommand::ToggleHierarchy => self.show_hierarchy = !self.show_hierarchy,
            MenuCommand::ToggleInspector => self.show_inspector = !self.show_inspector,
            MenuCommand::ToggleBottom => self.show_bottom = !self.show_bottom,
            MenuCommand::ShowContentBrowser => {
                self.show_bottom = true;
                self.bottom_tab = BottomTab::ContentBrowser;
            }
            MenuCommand::ShowConsole => {
                self.show_bottom = true;
                self.bottom_tab = BottomTab::Console;
            }
            MenuCommand::ResetLayout => {
                self.left_width = 240.0;
                self.right_width = 290.0;
                self.bottom_height = 210.0;
                self.show_hierarchy = true;
                self.show_inspector = true;
                self.show_bottom = true;
            }
            MenuCommand::SetNavMode(mode) => {
                self.engine.borrow_mut().set_navigation_mode(mode);
            }
            MenuCommand::SetGizmoOp(op) => {
                self.engine.borrow_mut().set_gizmo_operation(op);
            }
            MenuCommand::ToggleSnap => {
                let next = !self.engine.borrow().snap_enabled;
                self.engine.borrow_mut().set_snap_enabled(next);
            }
            MenuCommand::BuildScript | MenuCommand::RebuildScript => {
                let rebuild = cmd == MenuCommand::RebuildScript;
                if let Some(proj_dir) = self.engine.borrow().project_directory() {
                    let eng = self.engine.clone();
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
                                Ok(o) if o.status.success() => {
                                    "Script solution build succeeded.".to_string()
                                }
                                Ok(o) => format!(
                                    "Script build failed: {}",
                                    String::from_utf8_lossy(&o.stdout)
                                ),
                                Err(e) => format!("Failed to invoke dotnet build: {e}"),
                            };
                            eng.borrow_mut().logs.push_back(crate::engine::LogEntry {
                                level: 1,
                                message: msg,
                            });
                            cx.notify();
                        });
                    })
                    .detach();
                }
            }
        }
        cx.notify();
    }

    fn on_global_key_down(
        &mut self,
        ev: &KeyDownEvent,
        window: &mut Window,
        cx: &mut Context<Self>,
    ) {
        let mods = &ev.keystroke.modifiers;
        let key = ev.keystroke.key.as_str();
        if key == "escape" && self.open_menu.is_some() {
            self.open_menu = None;
            cx.notify();
            return;
        }
        if mods.control && key == "s" {
            self.execute_menu_command(MenuCommand::SaveScene, window, cx);
            return;
        }
        if mods.control && mods.shift && key == "z" || (mods.control && key == "y") {
            self.execute_menu_command(MenuCommand::Redo, window, cx);
            return;
        }
        if mods.control && key == "z" {
            self.execute_menu_command(MenuCommand::Undo, window, cx);
            return;
        }
        match key {
            "w" if !mods.control => {
                self.engine.borrow_mut().set_gizmo_operation(1);
                cx.notify();
            }
            "e" if !mods.control => {
                self.engine.borrow_mut().set_gizmo_operation(2);
                cx.notify();
            }
            "r" if !mods.control => {
                self.engine.borrow_mut().set_gizmo_operation(3);
                cx.notify();
            }
            "q" if !mods.control => {
                self.engine.borrow_mut().set_gizmo_operation(0);
                cx.notify();
            }
            "delete" => {
                if let Some(uuid) = self.engine.borrow().selected_entity {
                    if self.engine.borrow_mut().delete_entity(uuid) {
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

impl Render for EditorWorkspace {
    fn render(&mut self, window: &mut Window, cx: &mut Context<Self>) -> impl IntoElement {
        if !self.closing {
            let weak = cx.entity().downgrade();
            window.on_next_frame(move |window, cx| {
                let _ = weak.update(cx, |this, cx| this.tick_frame(window, cx));
            });
        }

        let selected_uuid = self.engine.borrow().selected_entity;
        let selected_entity = selected_uuid
            .and_then(|id| find_entity_in_tree(&self.hierarchy_cache, id).cloned());

        let menu_bar_el =
            render_menu_bar(&self.engine, self.open_menu, cx, Self::toggle_menu);

        let hierarchy_el = if self.show_hierarchy {
            Some(
                div()
                    .w(px(self.left_width))
                    .h_full()
                    .flex_shrink_0()
                    .child(self.hierarchy_panel.update(cx, |panel, cx| {
                        panel
                            .render_panel(&self.hierarchy_cache, selected_uuid, window, cx)
                            .into_any_element()
                    })),
            )
        } else {
            None
        };

        let viewport_el = self.viewport_panel.update(cx, |panel, cx| {
            panel
                .render_with_surface(self.shared_surface, window, cx)
                .into_any_element()
        });

        let bottom_el = if self.show_bottom {
            let tab_btn = |id: &'static str, label: &'static str, tab: BottomTab| {
                let active = self.bottom_tab == tab;
                div()
                    .id(id)
                    .h(px(18.0))
                    .px_2()
                    .flex()
                    .items_center()
                    .text_size(font_xs())
                    .cursor_pointer()
                    .bg(c(if active { PRIMARY_BG } else { BTN_BG }))
                    .border_1()
                    .border_color(c(BORDER))
                    .text_color(c(if active { PRIMARY_FG } else { TEXT_SECONDARY }))
                    .hover(|s| {
                        if active {
                            s
                        } else {
                            s.bg(c(BTN_HOVER)).text_color(c(TEXT))
                        }
                    })
                    .on_click(cx.listener(move |this, _, _, cx| {
                        this.bottom_tab = tab;
                        cx.notify();
                    }))
                    .child(label)
            };

            let cb_tab_el = tab_btn("tab-cb", "Content Browser", BottomTab::ContentBrowser);
            let con_tab_el = tab_btn("tab-console", "Console", BottomTab::Console);

            let body = match self.bottom_tab {
                BottomTab::ContentBrowser => self
                    .content_browser
                    .update(cx, |panel, cx| panel.render_panel(window, cx).into_any_element()),
                BottomTab::Console => self
                    .console_panel
                    .update(cx, |panel, cx| panel.render_panel(window, cx).into_any_element()),
            };

            Some(
                div()
                    .h(px(self.bottom_height))
                    .w_full()
                    .flex_shrink_0()
                    .flex()
                    .flex_col()
                    .child(
                        div()
                            .h(px(PANEL_HEADER_H))
                            .px_2()
                            .bg(c(HEADER_BG))
                            .border_b_1()
                            .border_color(c(BORDER))
                            .flex()
                            .items_center()
                            .gap_1()
                            .child(cb_tab_el)
                            .child(con_tab_el),
                    )
                    .child(div().flex_1().min_h_0().child(body)),
            )
        } else {
            None
        };

        let inspector_el = if self.show_inspector {
            Some(
                div()
                    .w(px(self.right_width))
                    .h_full()
                    .flex_shrink_0()
                    .child(self.inspector_panel.update(cx, |panel, cx| {
                        panel
                            .render_panel(selected_entity.as_ref(), window, cx)
                            .into_any_element()
                    })),
            )
        } else {
            None
        };

        let left_w = self.left_width;
        let right_w = self.right_width;
        let bottom_h = self.bottom_height;

        let dropdown_el = self.open_menu.map(|menu| {
            let eng = self.engine.borrow();
            let info = DropdownContext {
                has_project: eng.project_is_open(),
                can_undo: eng.can_undo(),
                can_redo: eng.can_redo(),
                vsync: eng.is_vsync(),
                show_hierarchy: self.show_hierarchy,
                show_inspector: self.show_inspector,
                show_bottom: self.show_bottom,
                nav_mode: eng.nav_mode,
                gizmo_op: eng.gizmo_op,
                snap_enabled: eng.snap_enabled,
            };
            drop(eng);
            render_menu_dropdown(menu, info, cx, Self::execute_menu_command)
        });

        div()
            .id("ignite-editor-root")
            .relative()
            .size_full()
            .flex()
            .flex_col()
            .bg(c(BG))
            .text_color(c(TEXT))
            .on_key_down(cx.listener(Self::on_global_key_down))
            .on_mouse_move(cx.listener(|this, ev: &MouseMoveEvent, window, cx| {
                if let Some((splitter, start_pos, start_size)) = this.active_drag {
                    let vp = window.viewport_size();
                    let max_w = f32::from(vp.width) * 0.45;
                    let max_h = f32::from(vp.height) * 0.60;
                    match splitter {
                        DockSplitter::Left => {
                            let delta = f32::from(ev.position.x) - start_pos;
                            this.left_width = (start_size + delta).clamp(160.0, max_w.max(200.0));
                        }
                        DockSplitter::Right => {
                            let delta = start_pos - f32::from(ev.position.x);
                            this.right_width = (start_size + delta).clamp(200.0, max_w.max(240.0));
                        }
                        DockSplitter::Bottom => {
                            let delta = start_pos - f32::from(ev.position.y);
                            this.bottom_height =
                                (start_size + delta).clamp(110.0, max_h.max(160.0));
                        }
                    }
                    cx.notify();
                }
            }))
            .on_mouse_up(
                MouseButton::Left,
                cx.listener(|this, _: &MouseUpEvent, _, _| {
                    this.active_drag = None;
                }),
            )
            .child(menu_bar_el)
            .child(
                div()
                    .flex_1()
                    .min_h_0()
                    .flex()
                    .flex_row()
                    .when_some(hierarchy_el, |this, el| {
                        this.child(el).child(
                            div()
                                .id("split-left")
                                .w(px(4.0))
                                .h_full()
                                .flex_shrink_0()
                                .bg(c(BORDER))
                                .hover(|s| s.bg(c(BORDER_STRONG)))
                                .cursor_col_resize()
                                .on_mouse_down(
                                    MouseButton::Left,
                                    cx.listener(move |ws, ev: &MouseDownEvent, _, _| {
                                        ws.active_drag = Some((
                                            DockSplitter::Left,
                                            f32::from(ev.position.x),
                                            left_w,
                                        ));
                                    }),
                                ),
                        )
                    })
                    .child(
                        div()
                            .flex_1()
                            .min_w_0()
                            .h_full()
                            .flex()
                            .flex_col()
                            .child(viewport_el)
                            .when_some(bottom_el, |this, el| {
                                this.child(
                                    div()
                                        .id("split-bottom")
                                        .h(px(4.0))
                                        .w_full()
                                        .flex_shrink_0()
                                        .bg(c(BORDER))
                                        .hover(|s| s.bg(c(BORDER_STRONG)))
                                        .cursor_row_resize()
                                        .on_mouse_down(
                                            MouseButton::Left,
                                            cx.listener(move |ws, ev: &MouseDownEvent, _, _| {
                                                ws.active_drag = Some((
                                                    DockSplitter::Bottom,
                                                    f32::from(ev.position.y),
                                                    bottom_h,
                                                ));
                                            }),
                                        ),
                                )
                                .child(el)
                            }),
                    )
                    .when_some(inspector_el, |this, el| {
                        this.child(
                            div()
                                .id("split-right")
                                .w(px(4.0))
                                .h_full()
                                .flex_shrink_0()
                                .bg(c(BORDER))
                                .hover(|s| s.bg(c(BORDER_STRONG)))
                                .cursor_col_resize()
                                .on_mouse_down(
                                    MouseButton::Left,
                                    cx.listener(move |ws, ev: &MouseDownEvent, _, _| {
                                        ws.active_drag = Some((
                                            DockSplitter::Right,
                                            f32::from(ev.position.x),
                                            right_w,
                                        ));
                                    }),
                                ),
                        )
                        .child(el)
                    }),
            )
            // Click-away backdrop when a menu dropdown is open
            .when_some(dropdown_el, |this, menu_el| {
                this.child(
                    div()
                        .id("menu-backdrop")
                        .occlude()
                        .absolute()
                        .top(px(26.0))
                        .left_0()
                        .right_0()
                        .bottom_0()
                        .on_mouse_down(
                            MouseButton::Left,
                            cx.listener(|ws, _, _, cx| {
                                ws.open_menu = None;
                                cx.notify();
                            }),
                        ),
                )
                .child(menu_el)
            })
    }
}
