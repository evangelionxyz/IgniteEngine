#![allow(dead_code)]

//! Main menu commands, overlays, and menu-trigger geometry.

use std::cell::RefCell;
use std::rc::Rc;

use gpui::{
    AnyElement, App, Bounds, Context, IntoElement, MouseButton, MouseDownEvent, MouseMoveEvent,
    ParentElement, Pixels, Styled, Window, WindowControlArea, canvas, div, prelude::*, px,
};

use crate::engine::{EngineBridge, SceneState};
use crate::ui::context_menu::MenuItem;
use crate::ui::controls::{ButtonSize, ButtonVariant, ui_button};
use crate::ui::dock::PanelId;
use crate::ui::icons::{Icon, lucide_icon};
use crate::ui::overlay::{EditorViewKind, OverlayState, notify_editor_views, notify_overlay_views};
use crate::ui::popover::PopoverPlacement;
use crate::ui::theme::{
    BORDER, BORDER_SUBTLE, BTN_ACTIVE, BTN_BG, BTN_HOVER, DANGER_BG, DANGER_HOVER, DANGER_TEXT,
    FONT_UI, HEADER_BG, PRIMARY_BG, PRIMARY_FG, RADIUS_MD, RADIUS_SM, STATUS_SUCCESS,
    STATUS_WARNING, SURFACE, TEXT, TEXT_MUTED, TEXT_SECONDARY, c, c_alpha, font_sm, font_xs,
};
use crate::ui::tooltip::TooltipExt;

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
/// Top-level menu group displayed by the editor.
pub enum TopMenu {
    File,
    Edit,
    View,
    Lighting,
    Script,
}

impl TopMenu {
    /// Ordered set of menus shown across the menu bar.
    pub const ALL: [TopMenu; 5] = [
        TopMenu::File,
        TopMenu::Edit,
        TopMenu::View,
        TopMenu::Lighting,
        TopMenu::Script,
    ];

    /// Returns this menu's position in [`TopMenu::ALL`].
    pub fn index(self) -> usize {
        match self {
            TopMenu::File => 0,
            TopMenu::Edit => 1,
            TopMenu::View => 2,
            TopMenu::Lighting => 3,
            TopMenu::Script => 4,
        }
    }

    /// Returns the visible label for this menu.
    pub fn label(self) -> &'static str {
        match self {
            TopMenu::File => "File",
            TopMenu::Edit => "Edit",
            TopMenu::View => "View",
            TopMenu::Lighting => "Lighting",
            TopMenu::Script => "Script",
        }
    }
}

#[derive(Clone, Debug, PartialEq, Eq)]
/// Command dispatched from a menu item to the workspace.
pub enum MenuCommand {
    NewScene,
    OpenScene,
    SaveScene,
    SaveSceneAs,
    NewProject,
    OpenProject,
    SaveProject,
    CloseProject,
    Exit,
    Undo,
    Redo,
    Duplicate,
    DeleteSelected,
    ToggleVsync,
    ToggleHierarchy,
    ToggleInspector,
    ToggleBottom,
    ShowContentBrowser,
    ShowConsole,
    ResetLayout,
    WideViewportPreset,
    TogglePanel(PanelId),
    AddInspector,
    AddContentBrowser,
    SetNavMode(i32),
    SetGizmoOp(i32),
    ToggleSnap,
    CreateDirectionalLight,
    CreatePointLight,
    CreateSpotLight,
    BakeGI,
    BakeReflectionProbes,
    ClearGIBakedData,
    CancelGIBake,
    OpenProjectSettings,
    OpenAssetImporter,
    BuildScript,
    RebuildScript,
    ScenePlay,
    SceneSimulate,
    SceneStop,
}

/// Shared bounds recorded for the five top-level menu triggers.
pub type MenuTriggerBounds = Rc<RefCell<[Bounds<Pixels>; 5]>>;

/// Creates an empty set of tracked menu-trigger bounds.
pub fn new_menu_trigger_bounds() -> MenuTriggerBounds {
    Rc::new(RefCell::new([Bounds::default(); 5]))
}

#[derive(Clone)]
/// State used to enable and display menu dropdown options.
pub struct DropdownContext {
    pub has_project: bool,
    pub can_undo: bool,
    pub can_redo: bool,
    pub vsync: bool,
    pub show_hierarchy: bool,
    pub show_inspector: bool,
    pub show_bottom: bool,
    pub nav_mode: i32,
    pub gizmo_op: i32,
    pub snap_enabled: bool,
}

#[derive(Clone)]
/// Render-time project, panel, and interaction state for menu overlays.
pub struct MenuBarOverlayContext {
    pub has_project: bool,
    pub can_undo: bool,
    pub can_redo: bool,
    pub undo_name: Option<String>,
    pub redo_name: Option<String>,
    pub vsync: bool,
    pub open_panels: Vec<PanelId>,
    pub nav_mode: i32,
    pub gizmo_op: i32,
    pub snap_enabled: bool,
    pub prefab_isolation: (bool, String),
}

impl From<&DropdownContext> for MenuBarOverlayContext {
    fn from(d: &DropdownContext) -> Self {
        let mut open_panels = vec![PanelId::Viewport];
        if d.show_hierarchy {
            open_panels.push(PanelId::Hierarchy);
        }
        if d.show_inspector {
            open_panels.push(PanelId::Inspector(0));
        }
        if d.show_bottom {
            open_panels.push(PanelId::ContentBrowser(0));
            open_panels.push(PanelId::Console);
        }
        Self {
            has_project: d.has_project,
            can_undo: d.can_undo,
            can_redo: d.can_redo,
            undo_name: None,
            redo_name: None,
            vsync: d.vsync,
            open_panels,
            nav_mode: d.nav_mode,
            gizmo_op: d.gizmo_op,
            snap_enabled: d.snap_enabled,
            prefab_isolation: (false, "Prefab".to_string()),
        }
    }
}

/// Builds the actionable menu rows for one top-level menu.
pub fn build_top_menu_items(
    menu: TopMenu,
    info: &MenuBarOverlayContext,
    dispatch: Rc<dyn Fn(MenuCommand, &mut Window, &mut App)>,
) -> Vec<MenuItem> {
    let cb = |cmd: MenuCommand| {
        let d = dispatch.clone();
        move |window: &mut Window, cx: &mut App| d(cmd.clone(), window, cx)
    };

    match menu {
        TopMenu::File => vec![
            MenuItem::action("New Scene", cb(MenuCommand::NewScene))
                .with_icon(Icon::FilePlus, None)
                .enabled(info.has_project),
            MenuItem::action("Open Scene...", cb(MenuCommand::OpenScene))
                .with_icon(Icon::FolderOpen, None)
                .enabled(info.has_project),
            MenuItem::action("Save Scene", cb(MenuCommand::SaveScene))
                .with_icon(Icon::Save, None)
                .with_shortcut("Ctrl+S")
                .enabled(info.has_project),
            MenuItem::action("Save Scene As...", cb(MenuCommand::SaveSceneAs))
                .enabled(info.has_project),
            MenuItem::Separator,
            MenuItem::action("Project Hub", cb(MenuCommand::TogglePanel(PanelId::ProjectHub)))
                .with_icon(Icon::FolderPlus, None),
            MenuItem::action("New Project...", cb(MenuCommand::NewProject))
                .with_icon(Icon::FolderPlus, None),
            MenuItem::action("Open Project...", cb(MenuCommand::OpenProject))
                .with_icon(Icon::FolderOpen, None),
            MenuItem::action("Save Project", cb(MenuCommand::SaveProject))
                .with_icon(Icon::Save, None)
                .enabled(info.has_project),
            MenuItem::action("Close Project", cb(MenuCommand::CloseProject))
                .enabled(info.has_project),
            MenuItem::Separator,
            MenuItem::action("Import Mesh / Asset...", cb(MenuCommand::OpenAssetImporter))
                .with_icon(Icon::FilePlus, None)
                .enabled(info.has_project),
            MenuItem::Separator,
            MenuItem::action("Exit", cb(MenuCommand::Exit))
                .with_icon(Icon::X, None)
                .with_shortcut("Alt+F4"),
        ],
        TopMenu::Edit => {
            let undo_label = match &info.undo_name {
                Some(n) if !n.is_empty() => format!("Undo {n}"),
                _ => "Undo".to_string(),
            };
            let redo_label = match &info.redo_name {
                Some(n) if !n.is_empty() => format!("Redo {n}"),
                _ => "Redo".to_string(),
            };
            vec![
                MenuItem::action(undo_label, cb(MenuCommand::Undo))
                    .with_icon(Icon::Undo2, None)
                    .with_shortcut("Ctrl+Z")
                    .enabled(info.can_undo),
                MenuItem::action(redo_label, cb(MenuCommand::Redo))
                    .with_icon(Icon::Redo2, None)
                    .with_shortcut("Ctrl+Y")
                    .enabled(info.can_redo),
                MenuItem::Separator,
                MenuItem::action("Duplicate Selection", cb(MenuCommand::Duplicate))
                    .with_icon(Icon::Copy, None)
                    .with_shortcut("Ctrl+D"),
                MenuItem::action("Delete Selection", cb(MenuCommand::DeleteSelected))
                    .with_icon(Icon::Trash2, None)
                    .with_shortcut("Del"),
                MenuItem::Separator,
                MenuItem::action("Project Settings...", cb(MenuCommand::OpenProjectSettings))
                    .with_icon(Icon::Settings, None)
                    .enabled(info.has_project),
            ]
        }
        TopMenu::View => {
            let has = |p: PanelId| info.open_panels.contains(&p);
            vec![
                MenuItem::Header("Panels".into()),
                MenuItem::toggle(
                    "Viewport",
                    has(PanelId::Viewport),
                    cb(MenuCommand::TogglePanel(PanelId::Viewport)),
                ),
                MenuItem::toggle(
                    "Scene Hierarchy",
                    has(PanelId::Hierarchy),
                    cb(MenuCommand::TogglePanel(PanelId::Hierarchy)),
                ),
                MenuItem::toggle(
                    "Inspector",
                    has(PanelId::Inspector(0)),
                    cb(MenuCommand::TogglePanel(PanelId::Inspector(0))),
                ),
                MenuItem::toggle(
                    "Content Browser",
                    has(PanelId::ContentBrowser(0)),
                    cb(MenuCommand::TogglePanel(PanelId::ContentBrowser(0))),
                ),
                MenuItem::toggle(
                    "Console",
                    has(PanelId::Console),
                    cb(MenuCommand::TogglePanel(PanelId::Console)),
                ),
                MenuItem::toggle(
                    "Code Editor",
                    has(PanelId::CodeEditor),
                    cb(MenuCommand::TogglePanel(PanelId::CodeEditor)),
                ),
                MenuItem::toggle(
                    "UI Studio",
                    has(PanelId::RmlUiStudio),
                    cb(MenuCommand::TogglePanel(PanelId::RmlUiStudio)),
                ),
                MenuItem::toggle(
                    "UI Inspector",
                    has(PanelId::UiInspector),
                    cb(MenuCommand::TogglePanel(PanelId::UiInspector)),
                ),
                MenuItem::toggle(
                    "Scene Renderer",
                    has(PanelId::SceneRenderer),
                    cb(MenuCommand::TogglePanel(PanelId::SceneRenderer)),
                ),
                MenuItem::toggle(
                    "Game Viewport",
                    has(PanelId::GameViewport),
                    cb(MenuCommand::TogglePanel(PanelId::GameViewport)),
                ),
                MenuItem::toggle(
                    "Network",
                    has(PanelId::Network),
                    cb(MenuCommand::TogglePanel(PanelId::Network)),
                ),
                MenuItem::toggle(
                    "Asset Registry",
                    has(PanelId::AssetRegistry),
                    cb(MenuCommand::TogglePanel(PanelId::AssetRegistry)),
                ),
                MenuItem::toggle(
                    "Animation Timeline",
                    has(PanelId::AnimTimeline),
                    cb(MenuCommand::TogglePanel(PanelId::AnimTimeline)),
                ),
                MenuItem::Separator,
                MenuItem::action("Inspector Tab", cb(MenuCommand::AddInspector))
                    .with_icon(Icon::Plus, None),
                MenuItem::action("Content Browser Tab", cb(MenuCommand::AddContentBrowser))
                    .with_icon(Icon::Plus, None),
                MenuItem::Separator,
                MenuItem::toggle("VSync", info.vsync, cb(MenuCommand::ToggleVsync)),
                MenuItem::Separator,
                MenuItem::action("Reset Default Layout", cb(MenuCommand::ResetLayout))
                    .with_icon(Icon::RefreshCw, None),
                MenuItem::action("Wide Viewport Preset", cb(MenuCommand::WideViewportPreset))
                    .with_icon(Icon::LayoutGrid, None),
            ]
        }
        TopMenu::Lighting => vec![
            MenuItem::Header("Camera Navigation".into()),
            MenuItem::toggle(
                "Orbit (Maya Style)",
                info.nav_mode == 0,
                cb(MenuCommand::SetNavMode(0)),
            ),
            MenuItem::toggle(
                "Fly (WASD + Look)",
                info.nav_mode == 1,
                cb(MenuCommand::SetNavMode(1)),
            ),
            MenuItem::toggle(
                "2D Pan / Zoom",
                info.nav_mode == 2,
                cb(MenuCommand::SetNavMode(2)),
            ),
            MenuItem::Separator,
            MenuItem::Header("Transform Gizmos".into()),
            MenuItem::toggle(
                "Select Only",
                info.gizmo_op == -1,
                cb(MenuCommand::SetGizmoOp(-1)),
            )
            .with_shortcut("Esc"),
            MenuItem::toggle(
                "Translate",
                info.gizmo_op == 0,
                cb(MenuCommand::SetGizmoOp(0)),
            )
            .with_shortcut("T"),
            MenuItem::toggle("Rotate", info.gizmo_op == 1, cb(MenuCommand::SetGizmoOp(1)))
                .with_shortcut("R"),
            MenuItem::toggle("Scale", info.gizmo_op == 2, cb(MenuCommand::SetGizmoOp(2)))
                .with_shortcut("E"),
            MenuItem::toggle(
                "2D Bounds",
                info.gizmo_op == 3,
                cb(MenuCommand::SetGizmoOp(3)),
            )
            .with_shortcut("Q"),
            MenuItem::toggle(
                "3D Bounds",
                info.gizmo_op == 4,
                cb(MenuCommand::SetGizmoOp(4)),
            )
            .with_shortcut("B"),
            MenuItem::toggle("Snap Grid", info.snap_enabled, cb(MenuCommand::ToggleSnap)),
            MenuItem::Separator,
            MenuItem::submenu(
                "Add Light",
                vec![
                    MenuItem::action("Directional Light", cb(MenuCommand::CreateDirectionalLight))
                        .with_icon(Icon::Sun, None),
                    MenuItem::action("Point Light", cb(MenuCommand::CreatePointLight))
                        .with_icon(Icon::Lightbulb, None),
                    MenuItem::action("Spot Light", cb(MenuCommand::CreateSpotLight))
                        .with_icon(Icon::Sparkles, None),
                ],
            )
            .with_icon(Icon::Sun, None),
            MenuItem::Separator,
            MenuItem::Header("Global Illumination".into()),
            MenuItem::action("Bake GI (Irradiance Volumes)", cb(MenuCommand::BakeGI))
                .with_icon(Icon::Sun, None),
            MenuItem::action(
                "Bake Reflection Probes",
                cb(MenuCommand::BakeReflectionProbes),
            )
            .with_icon(Icon::Sparkles, None),
            MenuItem::action("Clear Baked GI Data", cb(MenuCommand::ClearGIBakedData))
                .with_icon(Icon::Trash2, None),
            MenuItem::action("Cancel GI Bake", cb(MenuCommand::CancelGIBake))
                .with_icon(Icon::X, None),
        ],
        TopMenu::Script => vec![
            MenuItem::action("Build C#/Lua Scripts", cb(MenuCommand::BuildScript))
                .with_icon(Icon::Code, None),
            MenuItem::action("Rebuild All Scripts", cb(MenuCommand::RebuildScript))
                .with_icon(Icon::RefreshCw, None),
        ],
    }
}

/// Renders the context-aware menu overlay opened from the menu bar.
// Top menu bar with transport controls, status and window actions.
pub fn render_menu_bar_overlay(
    engine: &Rc<RefCell<EngineBridge>>,
    overlay: &Rc<RefCell<OverlayState>>,
    trigger_bounds: &MenuTriggerBounds,
    active_top_menu: &Rc<RefCell<Option<TopMenu>>>,
    menu_info: MenuBarOverlayContext,
    is_maximized: bool,
    dispatch: Rc<dyn Fn(MenuCommand, &mut Window, &mut App)>,
    _cx: &mut App,
) -> AnyElement {
    let (proj_name, scene_state, scene_saved) = {
        let eng = engine.borrow();
        (
            eng.project_name()
                .unwrap_or_else(|| "No Project".to_string()),
            eng.scene_state(),
            eng.scene_is_saved(),
        )
    };
    let in_prefab = menu_info.prefab_isolation.0;
    let prefab_name = menu_info.prefab_isolation.1.clone();
    let menu_is_open = overlay.borrow().context_menu.is_some();
    if !menu_is_open {
        *active_top_menu.borrow_mut() = None;
    }
    let current_top = *active_top_menu.borrow();

    let disp_play = dispatch.clone();
    let disp_sim = dispatch.clone();
    let eng_pause = engine.clone();
    let eng_step = engine.clone();
    let eng_eject = engine.clone();
    let pie_ejected = engine.borrow().scene_is_pie_ejected();
    let disp_stop = dispatch.clone();
    let disp_close = dispatch.clone();

    let status_dot = if scene_saved {
        STATUS_SUCCESS
    } else {
        STATUS_WARNING
    };

    div()
        .id("custom-title-bar")
        .h(px(34.0))
        .w_full()
        .pl_2p5()
        .flex()
        .flex_row()
        .items_center()
        .bg(c(HEADER_BG))
        .border_b_1()
        .border_color(c(BORDER_SUBTLE))
        .font_family(FONT_UI)
        // Left: App badge + top-level menus
        .child(
            div()
                .flex()
                .flex_row()
                .items_center()
                .gap_1()
                .flex_shrink_0()
                .child(
                    div()
                        .id("titlebar-brand")
                        .mr_1()
                        .px_1p5()
                        .h(px(20.0))
                        .rounded(px(RADIUS_SM))
                        .bg(c_alpha(STATUS_WARNING, 0x22))
                        .flex()
                        .items_center()
                        .gap_1()
                        .window_control_area(WindowControlArea::Drag)
                        .child(
                            div()
                                .text_size(font_xs())
                                .font_weight(gpui::FontWeight::BOLD)
                                .text_color(c(TEXT))
                                .child("IGNITE"),
                        ),
                )
                .children(TopMenu::ALL.into_iter().map(|menu| {
                    let is_open = menu_is_open && current_top == Some(menu);
                    let idx = menu.index();
                    let bounds_write = trigger_bounds.clone();
                    let bounds_click = trigger_bounds.clone();
                    let bounds_hover = trigger_bounds.clone();
                    let ov_click = overlay.clone();
                    let ov_hover = overlay.clone();
                    let top_click = active_top_menu.clone();
                    let top_hover = active_top_menu.clone();
                    let info_click = menu_info.clone();
                    let info_hover = menu_info.clone();
                    let disp_click = dispatch.clone();
                    let disp_hover = dispatch.clone();

                    div()
                        .id(("menu-top", idx))
                        .relative()
                        .px_2()
                        .h(px(22.0))
                        .rounded(px(RADIUS_SM))
                        .flex()
                        .items_center()
                        .text_size(font_sm())
                        .cursor_pointer()
                        .bg(c(if is_open { BTN_ACTIVE } else { HEADER_BG }))
                        .text_color(c(if is_open { TEXT } else { TEXT_SECONDARY }))
                        .hover(|s| s.bg(c(BTN_HOVER)).text_color(c(TEXT)))
                        .child(
                            canvas(
                                |_, _, _| {},
                                move |bounds, _, _, _| {
                                    bounds_write.borrow_mut()[idx] = bounds;
                                },
                            )
                            .absolute()
                            .size_full(),
                        )
                        .on_mouse_down(
                            MouseButton::Left,
                            move |ev: &MouseDownEvent, _window, cx| {
                                cx.stop_propagation();
                                let was_same = ov_click.borrow().context_menu.is_some()
                                    && *top_click.borrow() == Some(menu);
                                if was_same {
                                    ov_click.borrow_mut().close_context_menu();
                                    *top_click.borrow_mut() = None;
                                } else {
                                    let b = bounds_click.borrow()[idx];
                                    let items =
                                        build_top_menu_items(menu, &info_click, disp_click.clone());
                                    if f32::from(b.size.height) > 0.0 {
                                        ov_click.borrow_mut().open_anchored_menu(
                                            b,
                                            PopoverPlacement::BottomStart,
                                            items,
                                        );
                                    } else {
                                        ov_click.borrow_mut().open_context_menu(ev.position, items);
                                    }
                                    *top_click.borrow_mut() = Some(menu);
                                }
                                notify_editor_views(EditorViewKind::Workspace, cx);
                                notify_overlay_views(cx);
                            },
                        )
                        .on_mouse_move(move |_: &MouseMoveEvent, _, cx| {
                            if ov_hover.borrow().context_menu.is_some()
                                && *top_hover.borrow() != Some(menu)
                                && top_hover.borrow().is_some()
                            {
                                let b = bounds_hover.borrow()[idx];
                                if f32::from(b.size.height) > 0.0 {
                                    let items =
                                        build_top_menu_items(menu, &info_hover, disp_hover.clone());
                                    ov_hover.borrow_mut().open_anchored_menu(
                                        b,
                                        PopoverPlacement::BottomStart,
                                        items,
                                    );
                                    *top_hover.borrow_mut() = Some(menu);
                                    notify_editor_views(EditorViewKind::Workspace, cx);
                                    notify_overlay_views(cx);
                                }
                            }
                        })
                        .child(menu.label())
                })),
        )
        // Left drag region
        .child(
            div()
                .id("titlebar-drag-left")
                .flex_1()
                .h_full()
                .min_w(px(16.0))
                .window_control_area(WindowControlArea::Drag),
        )
        // Transport controls capsule
        .child(
            div()
                .flex_shrink_0()
                .p(px(2.0))
                .rounded(px(RADIUS_MD))
                .bg(c(SURFACE))
                .border_1()
                .border_color(c(BORDER_SUBTLE))
                .flex()
                .flex_row()
                .items_center()
                .gap_1()
                .on_mouse_down(MouseButton::Left, |_, _, cx| cx.stop_propagation())
                .when(scene_state == SceneState::Edit, |this| {
                    this.child(
                        ui_button(
                            "tb-play",
                            "Play",
                            ButtonVariant::Primary,
                            ButtonSize::Xs,
                            Some(Icon::Play),
                        )
                        .on_click(move |_, window, cx| {
                            disp_play(MenuCommand::ScenePlay, window, cx);
                        })
                        .with_tooltip("tb-play", "Play Scene in Runtime Mode"),
                    )
                    .child(
                        ui_button(
                            "tb-simulate",
                            "Simulate",
                            ButtonVariant::Secondary,
                            ButtonSize::Xs,
                            Some(Icon::Activity),
                        )
                        .on_click(move |_, window, cx| {
                            disp_sim(MenuCommand::SceneSimulate, window, cx);
                        })
                        .with_tooltip(
                            "tb-simulate",
                            "Simulate Physics & Scripts in Editor Viewport",
                        ),
                    )
                })
                .when(scene_state != SceneState::Edit, |this| {
                    this.child(
                        div()
                            .id("tb-pause")
                            .h(px(20.0))
                            .px_2()
                            .rounded(px(RADIUS_SM))
                            .flex()
                            .items_center()
                            .gap_1()
                            .bg(c(if scene_state == SceneState::Pause {
                                PRIMARY_BG
                            } else {
                                BTN_BG
                            }))
                            .text_color(c(if scene_state == SceneState::Pause {
                                PRIMARY_FG
                            } else {
                                TEXT_SECONDARY
                            }))
                            .text_size(font_xs())
                            .cursor_pointer()
                            .hover(|s| s.bg(c(BTN_HOVER)))
                            .on_click(move |_, _, cx| {
                                eng_pause.borrow().scene_pause();
                                notify_editor_views(EditorViewKind::Workspace, cx);
                                notify_overlay_views(cx);
                            })
                            .child(lucide_icon(
                                Icon::Pause,
                                11.0,
                                if scene_state == SceneState::Pause {
                                    PRIMARY_FG
                                } else {
                                    TEXT_SECONDARY
                                },
                            ))
                            .child("Pause")
                            .with_tooltip("tb-pause", "Pause / Resume Execution"),
                    )
                    .child(
                        ui_button(
                            "tb-step",
                            "Step",
                            ButtonVariant::Secondary,
                            ButtonSize::Xs,
                            Some(Icon::SkipForward),
                        )
                        .on_click(move |_, _, cx| {
                            eng_step.borrow().scene_step();
                            notify_editor_views(EditorViewKind::Workspace, cx);
                            notify_overlay_views(cx);
                        })
                        .with_tooltip("tb-step", "Step One Frame Forward"),
                    )
                    .child(
                        div()
                            .id("tb-eject")
                            .h(px(20.0))
                            .px_2()
                            .rounded(px(RADIUS_SM))
                            .flex()
                            .items_center()
                            .gap_1()
                            .bg(c(if pie_ejected { PRIMARY_BG } else { BTN_BG }))
                            .text_color(c(if pie_ejected {
                                PRIMARY_FG
                            } else {
                                TEXT_SECONDARY
                            }))
                            .text_size(font_xs())
                            .cursor_pointer()
                            .hover(|s| s.bg(c(BTN_HOVER)))
                            .on_click(move |_, _, cx| {
                                let next = !eng_eject.borrow().scene_is_pie_ejected();
                                eng_eject.borrow().scene_set_pie_ejected(next);
                                notify_editor_views(EditorViewKind::Workspace, cx);
                                notify_overlay_views(cx);
                            })
                            .child(lucide_icon(
                                Icon::Camera,
                                11.0,
                                if pie_ejected {
                                    PRIMARY_FG
                                } else {
                                    TEXT_SECONDARY
                                },
                            ))
                            .child(if pie_ejected { "Possess" } else { "Eject" })
                            .with_tooltip("tb-eject", "Eject / Possess PIE Camera for Live Inspection"),
                    )
                    .child(
                        ui_button(
                            "tb-stop",
                            "Stop",
                            ButtonVariant::Destructive,
                            ButtonSize::Xs,
                            Some(Icon::Square),
                        )
                        .on_click(move |_, window, cx| {
                            disp_stop(MenuCommand::SceneStop, window, cx);
                        })
                        .with_tooltip("tb-stop", "Stop Play / Simulate and Restore Scene"),
                    )
                }),
        )
        // Right drag region
        .child(
            div()
                .id("titlebar-drag-right")
                .flex_1()
                .h_full()
                .min_w(px(16.0))
                .window_control_area(WindowControlArea::Drag),
        )
        // Right status pills + native-style custom window caption buttons
        .child(
            div()
                .flex()
                .items_center()
                .gap_1p5()
                .flex_shrink_0()
                .when(in_prefab, |d| {
                    d.child(
                        div()
                            .h(px(20.0))
                            .px_2()
                            .rounded(px(RADIUS_SM))
                            .bg(c_alpha(crate::ui::theme::ACCENT_PREFAB, 0x28))
                            .border_1()
                            .border_color(c(crate::ui::theme::ACCENT_PREFAB))
                            .flex()
                            .items_center()
                            .gap_1()
                            .text_size(font_xs())
                            .text_color(c(crate::ui::theme::ACCENT_PREFAB))
                            .child(lucide_icon(
                                Icon::Package,
                                10.5,
                                crate::ui::theme::ACCENT_PREFAB,
                            ))
                            .child(format!("Prefab: {prefab_name}")),
                    )
                })
                .child(
                    div()
                        .id("titlebar-proj-pill")
                        .h(px(20.0))
                        .px_2()
                        .rounded(px(RADIUS_SM))
                        .bg(c(SURFACE))
                        .border_1()
                        .border_color(c(BORDER_SUBTLE))
                        .flex()
                        .items_center()
                        .gap_1p5()
                        .text_size(font_xs())
                        .text_color(c(TEXT_SECONDARY))
                        .window_control_area(WindowControlArea::Drag)
                        .child(
                            div()
                                .w(px(6.0))
                                .h(px(6.0))
                                .rounded(px(3.0))
                                .bg(c(status_dot)),
                        )
                        .child(if scene_saved {
                            proj_name
                        } else {
                            format!("{proj_name} *")
                        }),
                )
                // Window caption buttons (Min / Max / Close)
                .child(
                    div()
                        .ml_1()
                        .flex()
                        .items_center()
                        .h(px(34.0))
                        .on_mouse_down(MouseButton::Left, |_, _, cx| cx.stop_propagation())
                        .child(
                            div()
                                .id("win-btn-min")
                                .w(px(38.0))
                                .h_full()
                                .flex()
                                .items_center()
                                .justify_center()
                                .cursor_pointer()
                                .hover(|s| s.bg(c(BTN_HOVER)))
                                .on_click(|_, window, _| window.minimize_window())
                                .with_tooltip("win-btn-min", "Minimize Window")
                                .child(lucide_icon(Icon::Minus, 13.0, TEXT_SECONDARY)),
                        )
                        .child(
                            div()
                                .id("win-btn-max")
                                .w(px(38.0))
                                .h_full()
                                .flex()
                                .items_center()
                                .justify_center()
                                .cursor_pointer()
                                .hover(|s| s.bg(c(BTN_HOVER)))
                                .on_click(|_, window, _| window.zoom_window())
                                .with_tooltip(
                                    "win-btn-max",
                                    if is_maximized {
                                        "Restore Window"
                                    } else {
                                        "Maximize Window"
                                    },
                                )
                                .child(lucide_icon(
                                    if is_maximized {
                                        Icon::Copy
                                    } else {
                                        Icon::Square
                                    },
                                    11.5,
                                    TEXT_SECONDARY,
                                )),
                        )
                        .child(
                            div()
                                .id("win-btn-close")
                                .w(px(40.0))
                                .h_full()
                                .flex()
                                .items_center()
                                .justify_center()
                                .cursor_pointer()
                                .hover(|s| s.bg(c(0xC42B1CFF)))
                                .on_click(move |_, window, cx| {
                                    disp_close(MenuCommand::Exit, window, cx);
                                })
                                .with_tooltip("win-btn-close", "Close Editor")
                                .child(lucide_icon(Icon::X, 13.0, TEXT)),
                        ),
                ),
        )
        .into_any_element()
}

// Legacy wrapper preserved during incremental transition before workspace.rs updates in M2.
/// Renders the editor's top-level menu bar and tracks menu trigger bounds.
// Menu bar entry point for the workspace.
pub fn render_menu_bar<V: 'static>(
    engine: &Rc<RefCell<EngineBridge>>,
    open_menu: Option<TopMenu>,
    cx: &mut Context<V>,
    on_toggle_menu: impl Fn(&mut V, TopMenu, &mut Window, &mut Context<V>) + Copy + 'static,
) -> AnyElement {
    let (proj_name, scene_state, scene_saved) = {
        let eng = engine.borrow();
        (
            eng.project_name()
                .unwrap_or_else(|| "No Project".to_string()),
            eng.scene_state(),
            eng.scene_is_saved(),
        )
    };
    let eng_play = engine.clone();
    let _eng_sim = engine.clone();
    let eng_pause = engine.clone();
    let eng_step = engine.clone();
    let eng_stop = engine.clone();

    div()
        .h(px(30.0))
        .w_full()
        .px_2()
        .flex()
        .flex_row()
        .items_center()
        .justify_between()
        .bg(c(HEADER_BG))
        .border_b_1()
        .border_color(c(BORDER))
        .font_family(FONT_UI)
        .child(
            div()
                .flex()
                .flex_row()
                .items_center()
                .gap_1()
                .child(
                    div()
                        .mr_1p5()
                        .px_2()
                        .h(px(20.0))
                        .rounded(px(RADIUS_SM))
                        .bg(c_alpha(STATUS_WARNING, 0x20))
                        .flex()
                        .items_center()
                        .gap_1()
                        .child(lucide_icon(Icon::Flame, 11.5, STATUS_WARNING))
                        .child(
                            div()
                                .text_size(font_xs())
                                .font_weight(gpui::FontWeight::BOLD)
                                .text_color(c(TEXT))
                                .child("IGNITE"),
                        ),
                )
                .children(TopMenu::ALL.into_iter().map(|menu| {
                    let active = open_menu == Some(menu);
                    div()
                        .id(("menu-btn", menu.index()))
                        .px_2()
                        .h(px(22.0))
                        .rounded(px(RADIUS_SM))
                        .flex()
                        .items_center()
                        .text_size(font_sm())
                        .cursor_pointer()
                        .bg(c(if active { BTN_ACTIVE } else { HEADER_BG }))
                        .text_color(c(if active { TEXT } else { TEXT_SECONDARY }))
                        .hover(|s| s.bg(c(BTN_HOVER)).text_color(c(TEXT)))
                        .on_click(cx.listener(move |this, _, window, cx| {
                            on_toggle_menu(this, menu, window, cx);
                        }))
                        .child(menu.label())
                })),
        )
        .child(
            div()
                .flex()
                .flex_row()
                .items_center()
                .gap_1()
                .when(scene_state == SceneState::Edit, |this| {
                    this.child(
                        transport_btn("tb-play", "Play", Icon::Play, false).on_click(cx.listener(
                            move |_, _, _, cx| {
                                eng_play.borrow().scene_play();
                                cx.notify();
                            },
                        )),
                    )
                })
                .when(scene_state != SceneState::Edit, |this| {
                    this.child(
                        transport_btn("tb-pause", "Pause", Icon::Pause, false).on_click(
                            cx.listener(move |_, _, _, cx| {
                                eng_pause.borrow().scene_pause();
                                cx.notify();
                            }),
                        ),
                    )
                    .child(
                        transport_btn("tb-step", "Step", Icon::SkipForward, false).on_click(
                            cx.listener(move |_, _, _, cx| {
                                eng_step.borrow().scene_step();
                                cx.notify();
                            }),
                        ),
                    )
                    .child(
                        transport_btn("tb-stop", "Stop", Icon::Square, true).on_click(cx.listener(
                            move |_, _, _, cx| {
                                eng_stop.borrow().scene_stop();
                                cx.notify();
                            },
                        )),
                    )
                }),
        )
        .child(
            div()
                .flex()
                .items_center()
                .gap_2()
                .text_size(font_xs())
                .text_color(c(TEXT_MUTED))
                .child(if scene_saved {
                    proj_name
                } else {
                    format!("{proj_name} *")
                }),
        )
        .into_any_element()
}

fn transport_btn(
    id: &'static str,
    label: &'static str,
    ico: Icon,
    danger: bool,
) -> gpui::Stateful<gpui::Div> {
    let fg = if danger { DANGER_TEXT } else { TEXT_SECONDARY };
    div()
        .id(id)
        .h(px(20.0))
        .px_2()
        .rounded(px(RADIUS_SM))
        .flex()
        .items_center()
        .gap_1()
        .bg(c(if danger { DANGER_BG } else { BTN_BG }))
        .border_1()
        .border_color(c(BORDER))
        .text_size(font_xs())
        .text_color(c(fg))
        .cursor_pointer()
        .hover(move |s| s.bg(c(if danger { DANGER_HOVER } else { BTN_HOVER })))
        .child(lucide_icon(ico, 11.0, fg))
        .child(label)
}

/// Renders a dropdown menu and sends selected commands to the workspace.
// Legacy menu dropdown and its action rows.
pub fn render_menu_dropdown<V: 'static>(
    menu: TopMenu,
    info: DropdownContext,
    cx: &mut Context<V>,
    on_command: impl Fn(&mut V, MenuCommand, &mut Window, &mut Context<V>) + Copy + 'static,
) -> AnyElement {
    let left_offset = match menu {
        TopMenu::File => px(80.0),
        TopMenu::Edit => px(118.0),
        TopMenu::View => px(156.0),
        TopMenu::Lighting => px(198.0),
        TopMenu::Script => px(258.0),
    };
    let overlay_info = MenuBarOverlayContext::from(&info);
    let _ = &overlay_info;
    // Keep lightweight legacy dropdown functional until workspace.rs switches to OverlayState
    let rows = vec![
        ("New Scene", MenuCommand::NewScene, info.has_project),
        ("Save Scene", MenuCommand::SaveScene, info.has_project),
    ];
    div()
        .id("menu-dropdown")
        .occlude()
        .absolute()
        .top(px(30.0))
        .left(left_offset)
        .w(px(220.0))
        .py_1()
        .rounded(px(RADIUS_MD))
        .bg(c(SURFACE))
        .border_1()
        .border_color(c(BORDER))
        .flex()
        .flex_col()
        .children(rows.into_iter().enumerate().map(|(i, (lbl, cmd, en))| {
            div()
                .id(("dd", i))
                .px_2p5()
                .h(px(24.0))
                .mx_1()
                .rounded(px(RADIUS_SM))
                .flex()
                .items_center()
                .text_size(font_sm())
                .text_color(c(if en { TEXT } else { TEXT_MUTED }))
                .when(en, |d| {
                    d.cursor_pointer().hover(|s| s.bg(c(BTN_HOVER))).on_click(
                        cx.listener(move |this, _, w, cx| on_command(this, cmd.clone(), w, cx)),
                    )
                })
                .child(lbl)
        }))
        .into_any_element()
}
