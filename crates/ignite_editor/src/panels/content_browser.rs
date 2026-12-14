use std::cell::RefCell;
use std::path::{Path, PathBuf};
use std::rc::Rc;

use gpui::{Context, IntoElement, MouseButton, MouseDownEvent, ParentElement, Styled, Window, div, prelude::*, px};

use crate::engine::EngineBridge;
use crate::panels::inspector::InspectorTarget;
use crate::theme::{
    BORDER, BTN_BG, BTN_HOVER, HEADER_BG, PANEL_BG, PANEL_HEADER_H, PRIMARY_BG, PRIMARY_FG, ROW_H,
    SURFACE, TEXT, TEXT_MUTED, TEXT_SECONDARY, c, font_sm, font_xs,
};

#[derive(Clone, Debug)]
struct BrowserEntry {
    name: String,
    path: PathBuf,
    is_dir: bool,
    tag: &'static str,
}

pub struct ContentBrowserPanel {
    engine: Rc<RefCell<EngineBridge>>,
    inspector_target: Rc<RefCell<InspectorTarget>>,
    root_dir: Option<PathBuf>,
    current_dir: Option<PathBuf>,
    selected_path: Option<PathBuf>,
    folders: Vec<(String, PathBuf)>,
    entries: Vec<BrowserEntry>,
}

impl ContentBrowserPanel {
    pub fn new(
        engine: Rc<RefCell<EngineBridge>>,
        inspector_target: Rc<RefCell<InspectorTarget>>,
    ) -> Self {
        Self {
            engine,
            inspector_target,
            root_dir: None,
            current_dir: None,
            selected_path: None,
            folders: Vec::new(),
            entries: Vec::new(),
        }
    }

    pub fn sync_project_root(&mut self) {
        let asset_dir = self
            .engine
            .borrow()
            .project_asset_directory()
            .map(PathBuf::from);
        if asset_dir != self.root_dir {
            self.root_dir = asset_dir.clone();
            self.current_dir = asset_dir;
            self.selected_path = None;
            self.rescan();
        }
    }

    pub fn entry_count(&self) -> usize {
        self.entries.len()
    }

    pub fn rescan(&mut self) {
        self.entries.clear();
        self.folders.clear();

        if let Some(root) = &self.root_dir {
            self.folders.push(("Assets".to_string(), root.clone()));
            if let Ok(rd) = std::fs::read_dir(root) {
                let mut subdirs: Vec<(String, PathBuf)> = rd
                    .filter_map(|e| e.ok())
                    .filter(|e| e.path().is_dir())
                    .filter_map(|e| {
                        let name = e.file_name().to_string_lossy().into_owned();
                        if name.starts_with('.') {
                            None
                        } else {
                            Some((name, e.path()))
                        }
                    })
                    .collect();
                subdirs.sort_by(|a, b| a.0.to_lowercase().cmp(&b.0.to_lowercase()));
                self.folders.extend(subdirs);
            }
        }

        let Some(dir) = &self.current_dir else {
            return;
        };
        let Ok(rd) = std::fs::read_dir(dir) else {
            return;
        };

        let mut list: Vec<BrowserEntry> = rd
            .filter_map(|e| e.ok())
            .filter_map(|e| {
                let path = e.path();
                let name = e.file_name().to_string_lossy().into_owned();
                if name.starts_with('.') || name.ends_with(".meta") {
                    return None;
                }
                let is_dir = path.is_dir();
                let tag = if is_dir {
                    "DIR"
                } else {
                    asset_tag(&path)
                };
                Some(BrowserEntry {
                    name,
                    path,
                    is_dir,
                    tag,
                })
            })
            .collect();

        list.sort_by(|a, b| match (a.is_dir, b.is_dir) {
            (true, false) => std::cmp::Ordering::Less,
            (false, true) => std::cmp::Ordering::Greater,
            _ => a.name.to_lowercase().cmp(&b.name.to_lowercase()),
        });
        self.entries = list;
    }

    pub fn render_panel(&mut self, _window: &mut Window, cx: &mut Context<Self>) -> impl IntoElement {
        let can_up = match (&self.root_dir, &self.current_dir) {
            (Some(r), Some(c)) => c != r && c.starts_with(r),
            _ => false,
        };

        let crumbs = self.breadcrumbs();
        let folders = self.folders.clone();
        let entries = self.entries.clone();
        let current_dir = self.current_dir.clone();
        let selected_path = self.selected_path.clone();

        div()
            .flex()
            .flex_col()
            .size_full()
            .bg(c(PANEL_BG))
            // Navigation / breadcrumb bar
            .child(
                div()
                    .flex()
                    .items_center()
                    .justify_between()
                    .h(px(PANEL_HEADER_H))
                    .px_2()
                    .bg(c(HEADER_BG))
                    .border_b_1()
                    .border_color(c(BORDER))
                    .child(
                        div()
                            .flex()
                            .items_center()
                            .gap_1()
                            .child(
                                div()
                                    .id("cb-up")
                                    .h(px(18.0))
                                    .px_1p5()
                                    .flex()
                                    .items_center()
                                    .bg(c(BTN_BG))
                                    .border_1()
                                    .border_color(c(BORDER))
                                    .text_size(font_xs())
                                    .text_color(c(if can_up { TEXT_SECONDARY } else { TEXT_MUTED }))
                                    .when(can_up, |s| {
                                        s.cursor_pointer()
                                            .hover(|h| h.bg(c(BTN_HOVER)).text_color(c(TEXT)))
                                            .on_click(cx.listener(|this, _, _, cx| {
                                                if let Some(cur) = &this.current_dir {
                                                    if let Some(parent) = cur.parent() {
                                                        this.current_dir = Some(parent.to_path_buf());
                                                        this.rescan();
                                                        cx.notify();
                                                    }
                                                }
                                            }))
                                    })
                                    .child("Up"),
                            )
                            .children(crumbs.into_iter().enumerate().map(|(idx, (label, path))| {
                                div()
                                    .id(("cb-crumb", idx))
                                    .h(px(18.0))
                                    .px_1p5()
                                    .flex()
                                    .items_center()
                                    .text_size(font_xs())
                                    .text_color(c(TEXT_SECONDARY))
                                    .cursor_pointer()
                                    .hover(|s| s.bg(c(BTN_BG)).text_color(c(TEXT)))
                                    .on_click(cx.listener(move |this, _, _, cx| {
                                        this.current_dir = Some(path.clone());
                                        this.rescan();
                                        cx.notify();
                                    }))
                                    .child(format!("{label} /"))
                            })),
                    )
                    .child(
                        div()
                            .flex()
                            .items_center()
                            .gap_2()
                            .child(
                                div()
                                    .text_size(font_xs())
                                    .text_color(c(TEXT_MUTED))
                                    .child(format!("{} items", entries.len())),
                            )
                            .child(
                                div()
                                    .id("cb-refresh")
                                    .h(px(18.0))
                                    .px_1p5()
                                    .flex()
                                    .items_center()
                                    .bg(c(BTN_BG))
                                    .border_1()
                                    .border_color(c(BORDER))
                                    .text_size(font_xs())
                                    .text_color(c(TEXT_SECONDARY))
                                    .cursor_pointer()
                                    .hover(|s| s.bg(c(BTN_HOVER)).text_color(c(TEXT)))
                                    .on_click(cx.listener(|this, _, _, cx| {
                                        this.engine.borrow().asset_manager_refresh();
                                        this.rescan();
                                        cx.notify();
                                    }))
                                    .child("Refresh"),
                            ),
                    ),
            )
            // Body: left folder tree + right asset grid
            .child(
                div()
                    .flex_1()
                    .min_h_0()
                    .flex()
                    .flex_row()
                    .child(
                        div()
                            .id("cb-folders")
                            .w(px(155.0))
                            .h_full()
                            .overflow_y_scroll()
                            .border_r_1()
                            .border_color(c(BORDER))
                            .p_1()
                            .flex()
                            .flex_col()
                            .gap_0p5()
                            .children(folders.into_iter().enumerate().map(|(idx, (name, path))| {
                                let active = current_dir.as_ref() == Some(&path);
                                div()
                                    .id(("cb-dir", idx))
                                    .h(px(ROW_H))
                                    .px_2()
                                    .flex()
                                    .items_center()
                                    .text_size(font_sm())
                                    .cursor_pointer()
                                    .bg(c(if active { PRIMARY_BG } else { PANEL_BG }))
                                    .text_color(c(if active { PRIMARY_FG } else { TEXT_SECONDARY }))
                                    .hover(|s| {
                                        if active {
                                            s
                                        } else {
                                            s.bg(c(BTN_BG)).text_color(c(TEXT))
                                        }
                                    })
                                    .on_click(cx.listener(move |this, _, _, cx| {
                                        this.current_dir = Some(path.clone());
                                        this.rescan();
                                        cx.notify();
                                    }))
                                    .child(div().truncate().child(name))
                            })),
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
                            .gap_1p5()
                            .when(self.root_dir.is_none(), |this| {
                                this.child(
                                    div()
                                        .text_size(font_xs())
                                        .text_color(c(TEXT_MUTED))
                                        .child("Open a project to browse assets."),
                                )
                            })
                            .children(entries.into_iter().enumerate().map(|(idx, entry)| {
                                let is_selected = selected_path.as_ref() == Some(&entry.path);
                                let path = entry.path.clone();
                                let is_dir = entry.is_dir;
                                div()
                                    .id(("cb-tile", idx))
                                    .w(px(96.0))
                                    .h(px(58.0))
                                    .p_1p5()
                                    .flex()
                                    .flex_col()
                                    .justify_between()
                                    .cursor_pointer()
                                    .bg(c(if is_selected { PRIMARY_BG } else { SURFACE }))
                                    .border_1()
                                    .border_color(c(if is_selected { PRIMARY_BG } else { BORDER }))
                                    .hover(|s| {
                                        if is_selected {
                                            s
                                        } else {
                                            s.bg(c(BTN_BG)).border_color(c(TEXT_MUTED))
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
                                                    .is_some_and(|e| e.eq_ignore_ascii_case("ixscene"))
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
                                    .child(
                                        div()
                                            .flex()
                                            .items_center()
                                            .justify_between()
                                            .child(
                                                div()
                                                    .px_1()
                                                    .bg(c(if is_selected {
                                                        BTN_HOVER
                                                    } else {
                                                        BTN_BG
                                                    }))
                                                    .text_size(font_xs())
                                                    .text_color(c(if is_selected {
                                                        TEXT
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

fn asset_tag(path: &Path) -> &'static str {
    let ext = path
        .extension()
        .map(|s| s.to_string_lossy().to_ascii_lowercase())
        .unwrap_or_default();
    match ext.as_str() {
        "ixscene" => "SCN",
        "ixmat" => "MAT",
        "ixmesh" => "MSH",
        "ixprefab" => "PFB",
        "ixanim" | "ixanimctrl" => "ANM",
        "ixwdgt" => "WGT",
        "lua" => "LUA",
        "cs" => "CS",
        "fbx" | "gltf" | "glb" | "obj" => "MDL",
        "png" | "jpg" | "jpeg" | "tga" | "hdr" | "exr" => "TEX",
        "wav" | "ogg" | "mp3" => "AUD",
        _ => "DAT",
    }
}
