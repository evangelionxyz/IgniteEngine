#![allow(dead_code)]

use std::cell::RefCell;
use std::collections::{HashMap, HashSet};
use std::path::{Path, PathBuf};
use std::rc::Rc;

use gpui::{
    App, ClipboardItem, Context, Entity, FocusHandle, IntoElement, MouseButton, MouseDownEvent,
    ParentElement, Styled, Window, div, prelude::*, px,
};

use crate::engine::EngineBridge;
use crate::panels::inspector::InspectorTarget;
use crate::ui::context_menu::MenuItem;
use crate::ui::controls::{ButtonSize, ButtonVariant, icon_button, ui_button};
use crate::ui::icons::{Icon, lucide_icon};
use crate::ui::modal::ModalState;
use crate::ui::overlay::OverlayState;
use crate::ui::text_input::TextInput;
use crate::ui::theme::{
    ACCENT_ANIMATION, ACCENT_AUDIO, ACCENT_FOLDER, ACCENT_MATERIAL, ACCENT_MESH, ACCENT_PREFAB,
    ACCENT_SCRIPT_CS, ACCENT_SCRIPT_LUA, ACCENT_WIDGET, BORDER, BORDER_STRONG, BORDER_SUBTLE,
    BTN_BG, FONT_UI, HEADER_BG, PANEL_BG, PRIMARY_BG, PRIMARY_FG, RADIUS_MD, RADIUS_SM, RADIUS_XS,
    SURFACE, TEXT, TEXT_MUTED, TEXT_SECONDARY, c, c_alpha, font_xs,
};
use crate::ui::tree_view::{TreeCallbacks, TreeRow, TreeState, render_tree_view};

#[derive(Clone, Debug)]
struct AssetEntry {
    name: String,
    path: PathBuf,
    is_dir: bool,
    tag: &'static str,
    icon: Icon,
    accent: u32,
}

pub struct ContentBrowserPanel {
    engine: Rc<RefCell<EngineBridge>>,
    inspector_target: Rc<RefCell<InspectorTarget>>,
    overlay: Rc<RefCell<OverlayState>>,
    root_dir: Option<PathBuf>,
    current_dir: Option<PathBuf>,
    selected_path: Option<PathBuf>,
    entries: Vec<AssetEntry>,
    tree_state: Rc<RefCell<TreeState>>,
    search_input: Option<Entity<TextInput>>,
    needs_rescan: Rc<RefCell<bool>>,
}

impl ContentBrowserPanel {
    pub fn new(
        engine: Rc<RefCell<EngineBridge>>,
        inspector_target: Rc<RefCell<InspectorTarget>>,
    ) -> Self {
        let mut panel = Self {
            engine,
            inspector_target,
            overlay: Rc::new(RefCell::new(OverlayState::default())),
            root_dir: None,
            current_dir: None,
            selected_path: None,
            entries: Vec::new(),
            tree_state: Rc::new(RefCell::new(TreeState::default())),
            search_input: None,
            needs_rescan: Rc::new(RefCell::new(false)),
        };
        panel.sync_project_root();
        panel
    }

    pub fn set_overlay(&mut self, overlay: Rc<RefCell<OverlayState>>) {
        self.overlay = overlay;
    }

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
            self.rescan();
        }
    }

    pub fn entry_count(&self) -> usize {
        self.entries.len()
    }

    pub fn rescan(&mut self) {
        self.entries.clear();
        let Some(dir) = &self.current_dir else {
            return;
        };
        let Ok(read_dir) = std::fs::read_dir(dir) else {
            return;
        };
        let mut items: Vec<AssetEntry> = Vec::new();
        for entry in read_dir.flatten() {
            let path = entry.path();
            let name = entry.file_name().to_string_lossy().into_owned();
            if name.starts_with('.') {
                continue;
            }
            let is_dir = path.is_dir();
            let (tag, icon, accent) = asset_visuals(&path, is_dir);
            items.push(AssetEntry {
                name,
                path,
                is_dir,
                tag,
                icon,
                accent,
            });
        }
        items.sort_by(|a, b| {
            b.is_dir
                .cmp(&a.is_dir)
                .then_with(|| a.name.to_ascii_lowercase().cmp(&b.name.to_ascii_lowercase()))
        });
        self.entries = items;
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
                        cx.refresh_windows();
                    }
                }
            },
            window,
            cx,
        );
        overlay.borrow_mut().open_modal(modal);
        cx.refresh_windows();
    }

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
                            cx.refresh_windows();
                        }
                    }
                }
            },
            window,
            cx,
        );
        overlay.borrow_mut().open_modal(modal);
        cx.refresh_windows();
    }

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
                    cx.refresh_windows();
                }
            },
        );
        overlay.borrow_mut().open_modal(modal);
        cx.refresh_windows();
    }

    pub fn render_panel(&mut self, window: &mut Window, cx: &mut Context<Self>) -> impl IntoElement {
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

        let (folder_rows, folder_map) = self.collect_folder_tree_rows();
        let folder_map = Rc::new(folder_map);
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
                        cb.current_dir = Some(path);
                        cb.rescan();
                        cx.notify();
                    });
                }
            }),
            on_toggle_collapse: Rc::new(move |uid, _, cx| {
                let mut st = st_tree_collapse.borrow_mut();
                if !st.collapsed.remove(&uid) {
                    st.collapsed.insert(uid);
                }
                cx.refresh_windows();
            }),
            on_activate: Rc::new(move |uid, _, cx| {
                if let Some(path) = folder_map.get(&uid).cloned() {
                    view_entity.update(cx, |cb, cx| {
                        cb.current_dir = Some(path);
                        cb.rescan();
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
                        cx.refresh_windows();
                    })
                    .with_icon(Icon::RefreshCw, None),
                ];
                ov_tree.borrow_mut().open_context_menu(pos, items);
                cx.refresh_windows();
            }),
            on_drop: None,
            on_rename_commit: None,
            on_rename_cancel: None,
        };

        let folder_tree_el = render_tree_view(
            "cb-folder-tree",
            folder_rows,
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
        let cur_dir_btn = self.current_dir.clone();
        let eng_btn = self.engine.clone();
        let ov_btn = self.overlay.clone();
        let rescan_btn = self.needs_rescan.clone();

        div()
            .size_full()
            .flex()
            .flex_col()
            .bg(c(PANEL_BG))
            .font_family(FONT_UI)
            // Toolbar: navigation breadcrumbs + search + actions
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
                                icon_button("cb-up", Icon::ArrowUp, false, 20.0).when(
                                    can_up,
                                    |s| {
                                        s.on_click(cx.listener(|this, _, _, cx| {
                                            if let Some(cur) = &this.current_dir {
                                                if let Some(parent) = cur.parent() {
                                                    this.current_dir = Some(parent.to_path_buf());
                                                    this.rescan();
                                                    cx.notify();
                                                }
                                            }
                                        }))
                                    },
                                ),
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
                                        this.current_dir = Some(path.clone());
                                        this.rescan();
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
                            .gap_1p5()
                            .child(div().w(px(150.0)).child(search_el))
                            .child(
                                div()
                                    .text_size(font_xs())
                                    .text_color(c(TEXT_MUTED))
                                    .child(format!("{} items", visible_entries.len())),
                            )
                            .when_some(cur_dir_btn, |d, dir| {
                                d.child(
                                    icon_button("cb-new-folder", Icon::FolderPlus, false, 20.0)
                                        .on_click(move |_, window, cx| {
                                            ContentBrowserPanel::open_new_folder_modal(
                                                dir.clone(),
                                                eng_btn.clone(),
                                                ov_btn.clone(),
                                                rescan_btn.clone(),
                                                window,
                                                cx,
                                            );
                                        }),
                                )
                            })
                            .child(
                                ui_button(
                                    "cb-refresh",
                                    "Refresh",
                                    ButtonVariant::Secondary,
                                    ButtonSize::Xs,
                                    Some(Icon::RefreshCw),
                                )
                                .on_click(cx.listener(|this, _, _, cx| {
                                    this.engine.borrow().asset_manager_refresh();
                                    this.rescan();
                                    cx.notify();
                                })),
                            ),
                    ),
            )
            // Body: recursive folder tree + rounded asset grid
            .child(
                div()
                    .flex_1()
                    .min_h_0()
                    .flex()
                    .flex_row()
                    .child(
                        div()
                            .w(px(185.0))
                            .h_full()
                            .border_r_1()
                            .border_color(c(BORDER_SUBTLE))
                            .child(folder_tree_el),
                    )
                    .child(
                        div()
                            .id("cb-grid")
                            .flex_1()
                            .min_w_0()
                            .h_full()
                            .overflow_y_scroll()
                            .p_2()
                            .flex()
                            .flex_wrap()
                            .content_start()
                            .gap_2()
                            .on_mouse_down(MouseButton::Right, move |ev: &MouseDownEvent, _, cx| {
                                let Some(dir) = cur_dir_bg.clone() else {
                                    return;
                                };
                                let eng_n = eng_bg.clone();
                                let eng_r = eng_bg.clone();
                                let ov_n = ov_bg.clone();
                                let res_n = rescan_bg.clone();
                                let res_r = rescan_bg.clone();
                                let d_exp = dir.clone();
                                let items = vec![
                                    MenuItem::action("New Folder...", move |win, cx| {
                                        ContentBrowserPanel::open_new_folder_modal(
                                            dir.clone(),
                                            eng_n.clone(),
                                            ov_n.clone(),
                                            res_n.clone(),
                                            win,
                                            cx,
                                        );
                                    })
                                    .with_icon(Icon::FolderPlus, None),
                                    MenuItem::action("Refresh", move |_, cx| {
                                        eng_r.borrow().asset_manager_refresh();
                                        *res_r.borrow_mut() = true;
                                        cx.refresh_windows();
                                    })
                                    .with_icon(Icon::RefreshCw, None),
                                    MenuItem::action("Open in Explorer", move |_, _| {
                                        let _ = std::process::Command::new("explorer")
                                            .arg(&d_exp)
                                            .spawn();
                                    })
                                    .with_icon(Icon::ExternalLink, None),
                                ];
                                ov_bg.borrow_mut().open_context_menu(ev.position, items);
                                cx.refresh_windows();
                            })
                            .when(self.root_dir.is_none(), |this| {
                                this.child(
                                    div()
                                        .text_size(font_xs())
                                        .text_color(c(TEXT_MUTED))
                                        .child("Open a project to browse assets."),
                                )
                            })
                            .children(visible_entries.into_iter().enumerate().map(|(idx, entry)| {
                                let is_selected = selected_path.as_ref() == Some(&entry.path);
                                let path = entry.path.clone();
                                let path_ctx = entry.path.clone();
                                let is_dir = entry.is_dir;
                                let eng_item = self.engine.clone();
                                let tgt_item = self.inspector_target.clone();
                                let ov_item = self.overlay.clone();
                                let rescan_item = self.needs_rescan.clone();
                                let view_item = cx.entity().clone();

                                div()
                                    .id(("cb-tile", idx))
                                    .relative()
                                    .w(px(102.0))
                                    .h(px(74.0))
                                    .p_2()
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
                                        cx.listener(move |this, ev: &MouseDownEvent, _, cx| {
                                            this.selected_path = Some(path.clone());
                                            *this.inspector_target.borrow_mut() =
                                                InspectorTarget::Asset(path.clone());
                                            if ev.click_count >= 2 {
                                                if is_dir {
                                                    this.current_dir = Some(path.clone());
                                                    this.rescan();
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
                                                }
                                            }
                                            cx.notify();
                                        }),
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

                                            let mut items = Vec::new();
                                            if is_dir {
                                                items.push(
                                                    MenuItem::action("Open Folder", move |_, cx| {
                                                        let p = p_open.clone();
                                                        v_o.update(cx, |cb, cx| {
                                                            cb.current_dir = Some(p);
                                                            cb.rescan();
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
                                                        cx.refresh_windows();
                                                    })
                                                    .with_icon(Icon::Globe, None),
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
                                            cx.refresh_windows();
                                        },
                                    )
                                    .child(
                                        div()
                                            .flex()
                                            .items_center()
                                            .justify_between()
                                            .child(lucide_icon(
                                                entry.icon,
                                                18.0,
                                                if is_selected {
                                                    PRIMARY_FG
                                                } else {
                                                    entry.accent
                                                },
                                            ))
                                            .child(
                                                div()
                                                    .px_1()
                                                    .rounded(px(RADIUS_XS))
                                                    .bg(c_alpha(
                                                        if is_selected {
                                                            PRIMARY_FG
                                                        } else {
                                                            entry.accent
                                                        },
                                                        0x20,
                                                    ))
                                                    .text_size(font_xs())
                                                    .text_color(c(if is_selected {
                                                        PRIMARY_FG
                                                    } else {
                                                        TEXT_MUTED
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
                                            .child(entry.name),
                                    )
                                    // Colored bottom accent stripe
                                    .child(
                                        div()
                                            .absolute()
                                            .bottom_0()
                                            .left_0()
                                            .right_0()
                                            .h(px(2.5))
                                            .bg(c(entry.accent)),
                                    )
                            })),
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
        "ixmesh" => ("MSH", Icon::Box, ACCENT_MESH),
        "ixprefab" => ("PFB", Icon::Package, ACCENT_PREFAB),
        "ixanim" | "ixanimctrl" => ("ANM", Icon::Activity, ACCENT_ANIMATION),
        "ixwdgt" => ("WGT", Icon::LayoutGrid, ACCENT_WIDGET),
        "lua" => ("LUA", Icon::Code, ACCENT_SCRIPT_LUA),
        "cs" => ("CS", Icon::Code, ACCENT_SCRIPT_CS),
        "fbx" | "gltf" | "glb" | "obj" => ("MDL", Icon::Box, ACCENT_MESH),
        "png" | "jpg" | "jpeg" | "tga" | "hdr" | "exr" => ("TEX", Icon::Image, ACCENT_MATERIAL),
        "wav" | "ogg" | "mp3" => ("AUD", Icon::Volume2, ACCENT_AUDIO),
        _ => ("DAT", Icon::File, BORDER),
    }
}
