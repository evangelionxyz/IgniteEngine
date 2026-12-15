#![allow(dead_code)]

//! Asset registry browsing and metadata display.

use std::cell::{Cell, RefCell};
use std::rc::Rc;
use std::time::Duration;

use gpui::{
    App, Context, ElementId, Entity, EntityId, FocusHandle, IntoElement, ParentElement, Styled,
    UniformListScrollHandle, Window, div, prelude::*, px, uniform_list,
};

use crate::engine::EngineBridge;
use crate::ui::controls::{ButtonSize, ButtonVariant, segmented_pill, ui_badge, ui_button};
use crate::ui::icons::{Icon, lucide_icon};
use crate::ui::overlay::{
    EditorViewKind, notify_editor_views, register_editor_view, unregister_editor_view,
};
use crate::ui::scrollbar::uniform_list_scrollbar;
use crate::ui::text_input::TextInput;
use crate::ui::theme::{
    ACCENT_PREFAB, BORDER_SUBTLE, BTN_BG, BTN_HOVER, FONT_MONO, FONT_UI, HEADER_BG, PANEL_BG,
    RADIUS_SM, STATUS_INFO, STATUS_SUCCESS, STATUS_WARNING, SURFACE, TEXT, TEXT_MUTED,
    TEXT_SECONDARY, c, font_sm, font_xs,
};

/// Panel that lists registered assets and opens them in their editor.
pub struct AssetRegistryPanel {
    entity_id: Option<EntityId>,
    engine: Rc<RefCell<EngineBridge>>,
    search_input: Option<Entity<TextInput>>,
    search_query: String,
    search_generation: Rc<Cell<u64>>,
    type_filter: &'static str,
    scroll_handle: UniformListScrollHandle,
    on_open_asset: Option<Rc<dyn Fn(u64, &mut Window, &mut App)>>,
}

impl AssetRegistryPanel {
    /// Creates an asset registry panel backed by the shared engine bridge.
    pub fn new(engine: Rc<RefCell<EngineBridge>>) -> Self {
        Self {
            entity_id: None,
            engine,
            search_input: None,
            search_query: String::new(),
            search_generation: Rc::new(Cell::new(0)),
            type_filter: "All",
            scroll_handle: UniformListScrollHandle::new(),
            on_open_asset: None,
        }
    }

    /// Sets the callback used to open a selected asset.
    pub fn set_on_open_asset(&mut self, cb: Rc<dyn Fn(u64, &mut Window, &mut App)>) {
        self.on_open_asset = Some(cb);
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
        let owner = cx.entity().downgrade();
        let generation = self.search_generation.clone();
        let ent = cx.new(|cx| {
            TextInput::new("Filter registry by path or handle...", cx)
                .with_leading_icon(Icon::Search)
                .with_clearable(true)
                .with_compact(true)
                .on_debounced_change(
                    owner,
                    generation,
                    Duration::from_millis(100),
                    |this, value, cx| {
                        let query = value.trim().to_ascii_lowercase();
                        if this.search_query != query {
                            this.search_query = query;
                            cx.notify();
                        }
                    },
                )
        });
        self.search_input = Some(ent.clone());
        ent
    }

    /// Renders the registry table and its asset actions.
    pub fn render_panel(
        &mut self,
        _window: &mut Window,
        cx: &mut Context<Self>,
    ) -> impl IntoElement {
        if self.entity_id.is_none() {
            let id = cx.entity_id();
            self.entity_id = Some(id);
            register_editor_view(EditorViewKind::AssetRegistry, id);
        }
        let search_ent = self.ensure_search(cx);
        let query = self.search_query.clone();

        let raw_items = self.engine.borrow().asset_registry_entries();
        let total_count = raw_items.len();

        #[derive(Clone)]
        struct RegRow {
            handle: u64,
            path: String,
            asset_type: String,
            loaded: bool,
        }

        let rows: Vec<RegRow> = raw_items
            .into_iter()
            .filter_map(|e| {
                let handle = e.handle;
                if self.type_filter != "All"
                    && !e
                        .asset_type
                        .to_ascii_lowercase()
                        .contains(&self.type_filter.to_ascii_lowercase())
                {
                    return None;
                }
                if !query.is_empty()
                    && !e.norm_path.contains(&query)
                    && !format!("{handle}").contains(&query)
                {
                    return None;
                }
                Some(RegRow {
                    handle,
                    path: e.path,
                    asset_type: e.asset_type,
                    loaded: e.loaded,
                })
            })
            .collect();

        let eng_list = self.engine.clone();
        let rows_rc = Rc::new(rows);
        let list_len = rows_rc.len();

        div()
            .id("asset-registry-panel")
            .size_full()
            .flex()
            .flex_col()
            .bg(c(PANEL_BG))
            .font_family(FONT_UI)
            // Header
            .child(
                div()
                    .h(px(30.0))
                    .px_2()
                    .bg(c(HEADER_BG))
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
                            .gap_1p5()
                            .child(lucide_icon(Icon::Package, 13.0, ACCENT_PREFAB))
                            .child(
                                div()
                                    .text_size(font_sm())
                                    .font_weight(gpui::FontWeight::SEMIBOLD)
                                    .text_color(c(TEXT))
                                    .child("Asset Registry"),
                            )
                            .child(ui_badge(
                                format!("{list_len} / {total_count}"),
                                Some(STATUS_INFO),
                            )),
                    )
                    .child(
                        div()
                            .flex()
                            .items_center()
                            .gap_1()
                            .child(div().w(px(190.0)).child(search_ent))
                            .child(
                                ui_button(
                                    "ar-refresh",
                                    "Refresh",
                                    ButtonVariant::Secondary,
                                    ButtonSize::Xs,
                                    Some(Icon::RefreshCw),
                                )
                                .on_click(cx.listener(
                                    |this, _, _, cx| {
                                        this.engine.borrow().asset_manager_refresh();
                                        cx.notify();
                                    },
                                )),
                            ),
                    ),
            )
            // Type filter strip
            .child(
                div()
                    .h(px(26.0))
                    .px_2()
                    .bg(c(SURFACE))
                    .border_b_1()
                    .border_color(c(BORDER_SUBTLE))
                    .flex()
                    .items_center()
                    .gap_1()
                    .children(
                        [
                            "All",
                            "Scene",
                            "Prefab",
                            "StaticMesh",
                            "Material",
                            "Texture",
                            "Audio",
                            "Lua",
                        ]
                        .iter()
                        .enumerate()
                        .map(|(i, lbl)| {
                            let filter = *lbl;
                            segmented_pill(("ar-flt", i), filter, None, self.type_filter == filter)
                                .on_click(cx.listener(move |this, _, _, cx| {
                                    this.type_filter = filter;
                                    cx.notify();
                                }))
                        }),
                    ),
            )
            // Virtualized list
            .child(div().flex_1().min_h_0().p_1().child(if list_len == 0 {
                div()
                    .size_full()
                    .flex()
                    .items_center()
                    .justify_center()
                    .text_size(font_xs())
                    .text_color(c(TEXT_MUTED))
                    .child("No matching assets in registry.")
                    .into_any_element()
            } else {
                let open_cb_list = self.on_open_asset.clone();
                div()
                    .relative()
                    .size_full()
                    .child(
                        uniform_list("ar-list", list_len, move |range, _, _| {
                            range
                                .map(|idx| {
                                    let row = &rows_rc[idx];
                                    let h = row.handle;
                                    let e_re = eng_list.clone();
                                    let e_del = eng_list.clone();
                                    let open_cb = open_cb_list.clone();
                                    div()
                                        .id(ElementId::Name(format!("ar-row-{idx}").into()))
                                        .h(px(26.0))
                                        .px_2()
                                        .rounded(px(RADIUS_SM))
                                        .flex()
                                        .items_center()
                                        .justify_between()
                                        .gap_2()
                                        .bg(c(if idx % 2 == 0 { PANEL_BG } else { SURFACE }))
                                        .hover(|s| s.bg(c(BTN_HOVER)))
                                        .child(
                                            div()
                                                .flex_1()
                                                .min_w_0()
                                                .flex()
                                                .items_center()
                                                .gap_2()
                                                .child(
                                                    div()
                                                        .w(px(6.0))
                                                        .h(px(6.0))
                                                        .rounded(px(3.0))
                                                        .bg(c(if row.loaded {
                                                            STATUS_SUCCESS
                                                        } else {
                                                            STATUS_WARNING
                                                        })),
                                                )
                                                .child(
                                                    div()
                                                        .flex_1()
                                                        .min_w_0()
                                                        .text_size(font_xs())
                                                        .text_color(c(TEXT))
                                                        .truncate()
                                                        .child(row.path.clone()),
                                                )
                                                .child(
                                                    div()
                                                        .text_size(font_xs())
                                                        .font_family(FONT_MONO)
                                                        .text_color(c(TEXT_MUTED))
                                                        .child(format!("{h:#x}")),
                                                ),
                                        )
                                        .child(
                                            div()
                                                .flex()
                                                .items_center()
                                                .gap_1()
                                                .child(ui_badge(row.asset_type.clone(), None))
                                                .when_some(open_cb, |d, cb| {
                                                    d.child(
                                                        div()
                                                            .id(ElementId::Name(
                                                                format!("ar-ed-{idx}").into(),
                                                            ))
                                                            .h(px(18.0))
                                                            .px_1p5()
                                                            .rounded(px(RADIUS_SM))
                                                            .bg(c(BTN_BG))
                                                            .hover(|s| s.bg(c(BTN_HOVER)))
                                                            .text_size(font_xs())
                                                            .text_color(c(TEXT))
                                                            .flex()
                                                            .items_center()
                                                            .cursor_pointer()
                                                            .on_click(move |_, win, cx| {
                                                                cb(h, win, cx);
                                                            })
                                                            .child("Edit"),
                                                    )
                                                })
                                                .child(
                                                    div()
                                                        .id(ElementId::Name(
                                                            format!("ar-re-{idx}").into(),
                                                        ))
                                                        .h(px(18.0))
                                                        .px_1p5()
                                                        .rounded(px(RADIUS_SM))
                                                        .bg(c(BTN_BG))
                                                        .hover(|s| s.bg(c(BTN_HOVER)))
                                                        .text_size(font_xs())
                                                        .text_color(c(TEXT_SECONDARY))
                                                        .flex()
                                                        .items_center()
                                                        .cursor_pointer()
                                                        .on_click(move |_, _, cx| {
                                                            e_re.borrow().reimport_asset(h);
                                                            notify_editor_views(
                                                                EditorViewKind::AssetRegistry,
                                                                cx,
                                                            );
                                                        })
                                                        .child("Reimport"),
                                                )
                                                .child(
                                                    div()
                                                        .id(ElementId::Name(
                                                            format!("ar-del-{idx}").into(),
                                                        ))
                                                        .w(px(18.0))
                                                        .h(px(18.0))
                                                        .rounded(px(RADIUS_SM))
                                                        .bg(c(BTN_BG))
                                                        .hover(|s| s.bg(c(BTN_HOVER)))
                                                        .flex()
                                                        .items_center()
                                                        .justify_center()
                                                        .cursor_pointer()
                                                        .on_click(move |_, _, cx| {
                                                            e_del.borrow().delete_asset(h);
                                                            notify_editor_views(
                                                                EditorViewKind::AssetRegistry,
                                                                cx,
                                                            );
                                                            notify_editor_views(
                                                                EditorViewKind::ContentBrowser,
                                                                cx,
                                                            );
                                                        })
                                                        .child(lucide_icon(
                                                            Icon::Trash2,
                                                            10.0,
                                                            TEXT_SECONDARY,
                                                        )),
                                                ),
                                        )
                                        .into_any_element()
                                })
                                .collect()
                        })
                        .size_full()
                        .track_scroll(&self.scroll_handle),
                    )
                    .when_some(
                        uniform_list_scrollbar("ar-sb", &self.scroll_handle),
                        |d, sb| d.child(sb),
                    )
                    .into_any_element()
            }))
    }
}

impl Drop for AssetRegistryPanel {
    fn drop(&mut self) {
        if let Some(id) = self.entity_id {
            unregister_editor_view(EditorViewKind::AssetRegistry, id);
        }
    }
}

impl gpui::Render for AssetRegistryPanel {
    fn render(&mut self, window: &mut Window, cx: &mut Context<Self>) -> impl IntoElement {
        self.render_panel(window, cx)
    }
}
