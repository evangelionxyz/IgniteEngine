use std::cell::RefCell;
use std::rc::Rc;

use gpui::{AnyElement, Context, IntoElement, ParentElement, Styled, Window, div, prelude::*, px};

use crate::engine::{EngineBridge, SceneState};
use crate::theme::{
    BORDER, BTN_BG, BTN_HOVER, HEADER_BG, MENU_BAR_H, POPOVER_BG, PRIMARY_BG, PRIMARY_FG, TEXT,
    TEXT_DISABLED, TEXT_MUTED, TEXT_SECONDARY, c, font_sm, font_xs,
};

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum TopMenu {
    File,
    Edit,
    View,
    Lighting,
    Script,
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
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
    ToggleVsync,
    ToggleHierarchy,
    ToggleInspector,
    ToggleBottom,
    ShowContentBrowser,
    ShowConsole,
    ResetLayout,
    SetNavMode(i32),
    SetGizmoOp(i32),
    ToggleSnap,
    BuildScript,
    RebuildScript,
}

pub fn render_menu_bar<V: 'static>(
    engine: &Rc<RefCell<EngineBridge>>,
    open_menu: Option<TopMenu>,
    cx: &mut Context<V>,
    on_toggle_menu: impl Fn(&mut V, TopMenu, &mut Window, &mut Context<V>) + Copy + 'static,
) -> AnyElement {
    let (proj_name, scene_state, scene_saved, fps) = {
        let eng = engine.borrow();
        (
            eng.project_name()
                .unwrap_or_else(|| "No Project".to_string()),
            eng.scene_state(),
            eng.scene_is_saved(),
            eng.fps,
        )
    };

    let menu_trigger = |id: &'static str, label: &'static str, menu: TopMenu| {
        let is_open = open_menu == Some(menu);
        div()
            .id(id)
            .h(px(20.0))
            .px_2()
            .flex()
            .items_center()
            .text_size(font_sm())
            .cursor_pointer()
            .bg(c(if is_open { BTN_HOVER } else { HEADER_BG }))
            .text_color(c(if is_open { TEXT } else { TEXT_SECONDARY }))
            .hover(|s| s.bg(c(BTN_BG)).text_color(c(TEXT)))
            .on_click(cx.listener(move |this, _, window, cx| {
                on_toggle_menu(this, menu, window, cx);
            }))
            .child(label)
    };

    let transport_btn = |id: &'static str, label: &'static str, primary: bool| {
        div()
            .id(id)
            .h(px(19.0))
            .px_2()
            .flex()
            .items_center()
            .text_size(font_xs())
            .cursor_pointer()
            .bg(c(if primary { PRIMARY_BG } else { BTN_BG }))
            .border_1()
            .border_color(c(BORDER))
            .text_color(c(if primary { PRIMARY_FG } else { TEXT_SECONDARY }))
            .hover(|s| {
                if primary {
                    s
                } else {
                    s.bg(c(BTN_HOVER)).text_color(c(TEXT))
                }
            })
            .child(label)
    };

    let eng_play = engine.clone();
    let eng_sim = engine.clone();
    let eng_pause = engine.clone();
    let eng_step = engine.clone();
    let eng_stop = engine.clone();

    div()
        .flex()
        .items_center()
        .justify_between()
        .h(px(MENU_BAR_H))
        .px_2()
        .bg(c(HEADER_BG))
        .border_b_1()
        .border_color(c(BORDER))
        .child(
            div()
                .flex()
                .items_center()
                .gap_0p5()
                .child(
                    div()
                        .text_size(font_sm())
                        .font_weight(gpui::FontWeight::BOLD)
                        .text_color(c(TEXT))
                        .mr_2()
                        .child("IGNITE"),
                )
                .child(menu_trigger("menu-file", "File", TopMenu::File))
                .child(menu_trigger("menu-edit", "Edit", TopMenu::Edit))
                .child(menu_trigger("menu-view", "View", TopMenu::View))
                .child(menu_trigger("menu-lighting", "Lighting", TopMenu::Lighting))
                .child(menu_trigger("menu-script", "Script", TopMenu::Script)),
        )
        .child(
            div()
                .flex()
                .items_center()
                .gap_1()
                .when(scene_state == SceneState::Edit, |this| {
                    this.child(transport_btn("tb-play", "Play", true).on_click(
                        cx.listener(move |_, _, _, cx| {
                            eng_play.borrow().scene_play();
                            cx.notify();
                        }),
                    ))
                    .child(transport_btn("tb-sim", "Sim", false).on_click(
                        cx.listener(move |_, _, _, cx| {
                            eng_sim.borrow().scene_simulate();
                            cx.notify();
                        }),
                    ))
                })
                .when(scene_state != SceneState::Edit, |this| {
                    this.child(transport_btn("tb-pause", "Pause", false).on_click(
                        cx.listener(move |_, _, _, cx| {
                            eng_pause.borrow().scene_pause();
                            cx.notify();
                        }),
                    ))
                    .child(transport_btn("tb-step", "Step", false).on_click(
                        cx.listener(move |_, _, _, cx| {
                            eng_step.borrow().scene_step();
                            cx.notify();
                        }),
                    ))
                    .child(transport_btn("tb-stop", "Stop", true).on_click(
                        cx.listener(move |_, _, _, cx| {
                            eng_stop.borrow().scene_stop();
                            cx.notify();
                        }),
                    ))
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
                })
                .child(format!("{fps:.0} FPS")),
        )
        .into_any_element()
}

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

enum DropdownRow {
    Item {
        label: String,
        shortcut: &'static str,
        enabled: bool,
        checked: Option<bool>,
        cmd: MenuCommand,
    },
    Separator,
}

pub fn render_menu_dropdown<V: 'static>(
    menu: TopMenu,
    info: DropdownContext,
    cx: &mut Context<V>,
    on_command: impl Fn(&mut V, MenuCommand, &mut Window, &mut Context<V>) + Copy + 'static,
) -> AnyElement {
    let left_offset = match menu {
        TopMenu::File => px(58.0),
        TopMenu::Edit => px(96.0),
        TopMenu::View => px(134.0),
        TopMenu::Lighting => px(176.0),
        TopMenu::Script => px(236.0),
    };

    let rows: Vec<DropdownRow> = match menu {
        TopMenu::File => vec![
            DropdownRow::Item {
                label: "New Scene".into(),
                shortcut: "",
                enabled: info.has_project,
                checked: None,
                cmd: MenuCommand::NewScene,
            },
            DropdownRow::Item {
                label: "Open Scene...".into(),
                shortcut: "",
                enabled: info.has_project,
                checked: None,
                cmd: MenuCommand::OpenScene,
            },
            DropdownRow::Item {
                label: "Save Scene".into(),
                shortcut: "Ctrl+S",
                enabled: info.has_project,
                checked: None,
                cmd: MenuCommand::SaveScene,
            },
            DropdownRow::Item {
                label: "Save Scene As...".into(),
                shortcut: "",
                enabled: info.has_project,
                checked: None,
                cmd: MenuCommand::SaveSceneAs,
            },
            DropdownRow::Separator,
            DropdownRow::Item {
                label: "New Project...".into(),
                shortcut: "",
                enabled: true,
                checked: None,
                cmd: MenuCommand::NewProject,
            },
            DropdownRow::Item {
                label: "Open Project...".into(),
                shortcut: "",
                enabled: true,
                checked: None,
                cmd: MenuCommand::OpenProject,
            },
            DropdownRow::Item {
                label: "Save Project".into(),
                shortcut: "",
                enabled: info.has_project,
                checked: None,
                cmd: MenuCommand::SaveProject,
            },
            DropdownRow::Item {
                label: "Close Project".into(),
                shortcut: "",
                enabled: info.has_project,
                checked: None,
                cmd: MenuCommand::CloseProject,
            },
            DropdownRow::Separator,
            DropdownRow::Item {
                label: "Exit".into(),
                shortcut: "",
                enabled: true,
                checked: None,
                cmd: MenuCommand::Exit,
            },
        ],
        TopMenu::Edit => vec![
            DropdownRow::Item {
                label: "Undo".into(),
                shortcut: "Ctrl+Z",
                enabled: info.can_undo,
                checked: None,
                cmd: MenuCommand::Undo,
            },
            DropdownRow::Item {
                label: "Redo".into(),
                shortcut: "Ctrl+Shift+Z",
                enabled: info.can_redo,
                checked: None,
                cmd: MenuCommand::Redo,
            },
            DropdownRow::Separator,
            DropdownRow::Item {
                label: "VSync".into(),
                shortcut: "",
                enabled: true,
                checked: Some(info.vsync),
                cmd: MenuCommand::ToggleVsync,
            },
        ],
        TopMenu::View => vec![
            DropdownRow::Item {
                label: "Scene Hierarchy".into(),
                shortcut: "",
                enabled: true,
                checked: Some(info.show_hierarchy),
                cmd: MenuCommand::ToggleHierarchy,
            },
            DropdownRow::Item {
                label: "Inspector".into(),
                shortcut: "",
                enabled: true,
                checked: Some(info.show_inspector),
                cmd: MenuCommand::ToggleInspector,
            },
            DropdownRow::Item {
                label: "Bottom Dock".into(),
                shortcut: "",
                enabled: true,
                checked: Some(info.show_bottom),
                cmd: MenuCommand::ToggleBottom,
            },
            DropdownRow::Separator,
            DropdownRow::Item {
                label: "Content Browser".into(),
                shortcut: "",
                enabled: true,
                checked: None,
                cmd: MenuCommand::ShowContentBrowser,
            },
            DropdownRow::Item {
                label: "Console".into(),
                shortcut: "",
                enabled: true,
                checked: None,
                cmd: MenuCommand::ShowConsole,
            },
            DropdownRow::Separator,
            DropdownRow::Item {
                label: "Reset Layout".into(),
                shortcut: "",
                enabled: true,
                checked: None,
                cmd: MenuCommand::ResetLayout,
            },
        ],
        TopMenu::Lighting => vec![
            DropdownRow::Item {
                label: "Orbit Camera".into(),
                shortcut: "",
                enabled: true,
                checked: Some(info.nav_mode == 0),
                cmd: MenuCommand::SetNavMode(0),
            },
            DropdownRow::Item {
                label: "Fly Camera".into(),
                shortcut: "",
                enabled: true,
                checked: Some(info.nav_mode == 1),
                cmd: MenuCommand::SetNavMode(1),
            },
            DropdownRow::Item {
                label: "2D Camera".into(),
                shortcut: "",
                enabled: true,
                checked: Some(info.nav_mode == 2),
                cmd: MenuCommand::SetNavMode(2),
            },
            DropdownRow::Separator,
            DropdownRow::Item {
                label: "Gizmo: Select".into(),
                shortcut: "Q",
                enabled: true,
                checked: Some(info.gizmo_op == 0),
                cmd: MenuCommand::SetGizmoOp(0),
            },
            DropdownRow::Item {
                label: "Gizmo: Move".into(),
                shortcut: "W",
                enabled: true,
                checked: Some(info.gizmo_op == 1),
                cmd: MenuCommand::SetGizmoOp(1),
            },
            DropdownRow::Item {
                label: "Gizmo: Rotate".into(),
                shortcut: "E",
                enabled: true,
                checked: Some(info.gizmo_op == 2),
                cmd: MenuCommand::SetGizmoOp(2),
            },
            DropdownRow::Item {
                label: "Gizmo: Scale".into(),
                shortcut: "R",
                enabled: true,
                checked: Some(info.gizmo_op == 3),
                cmd: MenuCommand::SetGizmoOp(3),
            },
            DropdownRow::Item {
                label: "Snapping".into(),
                shortcut: "",
                enabled: true,
                checked: Some(info.snap_enabled),
                cmd: MenuCommand::ToggleSnap,
            },
        ],
        TopMenu::Script => vec![
            DropdownRow::Item {
                label: "Build Solution".into(),
                shortcut: "",
                enabled: info.has_project,
                checked: None,
                cmd: MenuCommand::BuildScript,
            },
            DropdownRow::Item {
                label: "Rebuild Solution".into(),
                shortcut: "",
                enabled: info.has_project,
                checked: None,
                cmd: MenuCommand::RebuildScript,
            },
        ],
    };

    div()
        .id("menu-dropdown")
        .occlude()
        .absolute()
        .top(px(MENU_BAR_H))
        .left(left_offset)
        .w(px(210.0))
        .py_1()
        .bg(c(POPOVER_BG))
        .border_1()
        .border_color(c(BORDER))
        .shadow_md()
        .flex()
        .flex_col()
        .children(rows.into_iter().enumerate().map(|(idx, row)| match row {
            DropdownRow::Separator => div()
                .h(px(1.0))
                .my_1()
                .mx_1()
                .bg(c(BORDER))
                .into_any_element(),
            DropdownRow::Item {
                label,
                shortcut,
                enabled,
                checked,
                cmd,
            } => {
                let prefix = match checked {
                    Some(true) => "* ",
                    Some(false) => "  ",
                    None => "  ",
                };
                div()
                    .id(("menu-item", idx))
                    .h(px(22.0))
                    .px_2p5()
                    .flex()
                    .items_center()
                    .justify_between()
                    .text_size(font_sm())
                    .text_color(c(if enabled { TEXT_SECONDARY } else { TEXT_DISABLED }))
                    .when(enabled, |s| {
                        s.cursor_pointer()
                            .hover(|h| h.bg(c(BTN_HOVER)).text_color(c(TEXT)))
                            .on_click(cx.listener(move |this, _, window, cx| {
                                on_command(this, cmd, window, cx);
                            }))
                    })
                    .child(format!("{prefix}{label}"))
                    .when(!shortcut.is_empty(), |s| {
                        s.child(
                            div()
                                .text_size(font_xs())
                                .text_color(c(TEXT_MUTED))
                                .child(shortcut),
                        )
                    })
                    .into_any_element()
            }
        }))
        .into_any_element()
}
