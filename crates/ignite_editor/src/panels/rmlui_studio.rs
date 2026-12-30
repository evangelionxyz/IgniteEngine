#![allow(dead_code)]

//! Dedicated RmlUi HTML/CSS Live Preview & Inspection Studio panel.
//!
//! Renders an isolated offscreen `RmlUiPreviewSession` (aux shared surface id = 2)
//! alongside the `CodeEditorPanel` with debounced in-memory hot reload, resolution/DPI/scale
//! presets, interactive element picking, DOM tree inspection, computed styles, and clickable
//! RmlUi diagnostics.

use std::cell::{Cell, RefCell};
use std::path::{Path, PathBuf};
use std::rc::Rc;

use gpui::{
    AnyElement, Bounds, Context, ElementId, FocusHandle, IntoElement, MouseButton, MouseDownEvent,
    MouseMoveEvent, MouseUpEvent, ObjectFit, ParentElement, Pixels, Point, ScrollEvent,
    ScrollHandle, Styled, Window, WindowsSharedSurface, div, prelude::*, px, surface,
};
use serde_json::{Value, json};

use crate::engine::EngineBridge;
use crate::ui::context_menu::MenuItem;
use crate::ui::controls::{ButtonSize, ButtonVariant, segmented_pill, ui_badge, ui_button, ui_switch};
use crate::ui::drag_number::ui_drag_number;
use crate::ui::icons::Icon;
use crate::ui::overlay::{OverlayState, notify_overlay_views};
use crate::ui::popover::{
    PopoverPlacement, TriggerBoundsMap, get_trigger_bounds, new_trigger_bounds_map, ui_combo_box,
};
use crate::ui::scrollbar::{AxisMode, scroll_area};
use crate::ui::theme::{
    ACCENT_CAMERA, ACCENT_WIDGET, BG, BORDER_SUBTLE, FONT_MONO, FONT_UI, HEADER_BG, PANEL_BG,
    RADIUS_SM, SURFACE, TEXT, TEXT_MUTED, TEXT_SECONDARY, c, c_alpha, font_xs,
};

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum StudioResolutionPreset {
    Fit,
    Res1920x1080,
    Res1280x720,
    Res2560x1440,
    Res800x600,
    Res390x844,
}

impl StudioResolutionPreset {
    pub const ALL: [StudioResolutionPreset; 6] = [
        Self::Fit,
        Self::Res1920x1080,
        Self::Res1280x720,
        Self::Res2560x1440,
        Self::Res800x600,
        Self::Res390x844,
    ];

    pub fn label(self) -> &'static str {
        match self {
            Self::Fit => "Fit",
            Self::Res1920x1080 => "1920×1080",
            Self::Res1280x720 => "1280×720",
            Self::Res2560x1440 => "2560×1440",
            Self::Res800x600 => "800×600",
            Self::Res390x844 => "390×844",
        }
    }

    pub fn dimensions(self) -> Option<(u32, u32)> {
        match self {
            Self::Fit => None,
            Self::Res1920x1080 => Some((1920, 1080)),
            Self::Res1280x720 => Some((1280, 720)),
            Self::Res2560x1440 => Some((2560, 1440)),
            Self::Res800x600 => Some((800, 600)),
            Self::Res390x844 => Some((390, 844)),
        }
    }
}

/// Converts numeric CSS/RCSS `px` lengths outside comments/strings to `dp`,
/// optionally preserving crisp `1px` borders.
pub fn convert_css_px_to_dp(rcss: &str, preserve_one_px: bool) -> String {
    let bytes = rcss.as_bytes();
    let mut out = String::with_capacity(rcss.len());
    let mut i = 0usize;
    let mut in_comment = false;
    let mut in_quote: Option<u8> = None;

    while i < bytes.len() {
        if in_comment {
            if i + 1 < bytes.len() && bytes[i] == b'*' && bytes[i + 1] == b'/' {
                out.push_str("*/");
                i += 2;
                in_comment = false;
            } else {
                let ch = rcss[i..].chars().next().unwrap();
                out.push(ch);
                i += ch.len_utf8();
            }
            continue;
        }
        if let Some(q) = in_quote {
            let ch = rcss[i..].chars().next().unwrap();
            out.push(ch);
            i += ch.len_utf8();
            if ch == '\\' && i < bytes.len() {
                let esc = rcss[i..].chars().next().unwrap();
                out.push(esc);
                i += esc.len_utf8();
            } else if ch as u32 == q as u32 {
                in_quote = None;
            }
            continue;
        }
        if i + 1 < bytes.len() && bytes[i] == b'/' && bytes[i + 1] == b'*' {
            out.push_str("/*");
            i += 2;
            in_comment = true;
            continue;
        }
        if bytes[i] == b'"' || bytes[i] == b'\'' {
            in_quote = Some(bytes[i]);
            out.push(bytes[i] as char);
            i += 1;
            continue;
        }

        let is_num_start = bytes[i].is_ascii_digit()
            || (bytes[i] == b'.' && i + 1 < bytes.len() && bytes[i + 1].is_ascii_digit());
        if is_num_start {
            let prev_ident = out
                .chars()
                .last()
                .is_some_and(|c| c.is_ascii_alphanumeric() || c == '_' || c == '-');
            let mut j = i;
            let mut saw_dot = false;
            while j < bytes.len()
                && (bytes[j].is_ascii_digit() || (!saw_dot && bytes[j] == b'.'))
            {
                if bytes[j] == b'.' {
                    saw_dot = true;
                }
                j += 1;
            }
            let is_px = !prev_ident
                && j + 1 < bytes.len()
                && bytes[j].eq_ignore_ascii_case(&b'p')
                && bytes[j + 1].eq_ignore_ascii_case(&b'x')
                && (j + 2 >= bytes.len()
                    || !(bytes[j + 2].is_ascii_alphanumeric()
                        || bytes[j + 2] == b'_'
                        || bytes[j + 2] == b'-'));
            if is_px {
                let num_str = &rcss[i..j];
                let val = num_str.parse::<f64>().unwrap_or(0.0);
                out.push_str(num_str);
                if preserve_one_px && (val - 1.0).abs() < 1e-6 {
                    out.push_str(&rcss[j..j + 2]);
                } else {
                    out.push_str("dp");
                }
                i = j + 2;
                continue;
            }
        }

        let ch = rcss[i..].chars().next().unwrap();
        out.push(ch);
        i += ch.len_utf8();
    }
    out
}

/// Discovers a linked or sibling `.rcss`/`.css` stylesheet path for an `.rml`/`.html` file.
pub fn find_linked_stylesheet_href(rml: &str) -> Option<String> {
    let lower = rml.to_ascii_lowercase();
    let mut search = 0usize;
    while let Some(rel) = lower[search..].find("<link") {
        let start = search + rel;
        let end = lower[start..].find('>').map(|e| start + e)?;
        let tag = &rml[start..end];
        let tag_l = &lower[start..end];
        if tag_l.contains("text/rcss") || tag_l.contains("stylesheet") {
            if let Some(href_pos) = tag_l.find("href=") {
                let rest = tag[href_pos + 5..].trim_start();
                if let Some(q) = rest.chars().next().filter(|&c| c == '"' || c == '\'') {
                    let after = &rest[1..];
                    if let Some(close) = after.find(q) {
                        let href = after[..close].trim();
                        if !href.is_empty() {
                            return Some(href.to_string());
                        }
                    }
                }
            }
        }
        search = end + 1;
    }
    None
}

/// Resolves a paired stylesheet path relative to an `.rml`/`.html` document path.
pub fn resolve_paired_rcss_path(doc_path: &Path, rml_source: &str) -> Option<PathBuf> {
    let parent = doc_path.parent()?;
    if let Some(href) = find_linked_stylesheet_href(rml_source) {
        let p = parent.join(href);
        return Some(p);
    }
    let rcss = doc_path.with_extension("rcss");
    if rcss.exists() {
        return Some(rcss);
    }
    let css = doc_path.with_extension("css");
    css.exists().then_some(css)
}

/// Shared inspection state synchronized between `RmlUiStudioPanel` (live preview)
/// and `UiInspectorPanel` (DOM Tree + Computed Styles window).
pub struct UiStudioSharedState {
    pub dom_tree: Vec<Value>,
    pub diagnostics: Vec<Value>,
    pub mock_bindings: Vec<Value>,
    pub pending_diagnostic_jump: Option<(String, u32)>,
    pub picked: Option<Value>,
    pub inspect_mode: bool,
    pub active_doc_label: String,
    pub active_base_dir: Option<PathBuf>,
    pub manual_reload_requested: Cell<bool>,
}

impl Default for UiStudioSharedState {
    fn default() -> Self {
        Self {
            dom_tree: Vec::new(),
            diagnostics: Vec::new(),
            mock_bindings: Vec::new(),
            pending_diagnostic_jump: None,
            picked: None,
            inspect_mode: false,
            active_doc_label: "No UI Document".to_string(),
            active_base_dir: None,
            manual_reload_requested: Cell::new(false),
        }
    }
}

/// Dedicated GPUI panel hosting the isolated RmlUi Live Preview Studio.
pub struct RmlUiStudioPanel {
    engine: Rc<RefCell<EngineBridge>>,
    overlay: Rc<RefCell<OverlayState>>,
    trigger_bounds: TriggerBoundsMap,
    pub focus_handle: FocusHandle,
    shared_surface: Option<WindowsSharedSurface>,
    host_bounds: Rc<RefCell<Bounds<Pixels>>>,
    preview_rect: Rc<RefCell<Bounds<Pixels>>>,
    last_host_size: Rc<Cell<(u32, u32)>>,

    pub res_preset: StudioResolutionPreset,
    pub dpi_scale: f32,
    pub scale_mode: i32,
    pub backdrop: i32,
    pub debugger_visible: bool,
    pub auto_reload: bool,
    pub diagnostics_expanded: bool,
    pub mock_drawer_expanded: bool,

    pub shared: Rc<RefCell<UiStudioSharedState>>,
    inspector_entity: Option<gpui::WeakEntity<UiInspectorPanel>>,
}

impl RmlUiStudioPanel {
    pub fn new(
        engine: Rc<RefCell<EngineBridge>>,
        shared: Rc<RefCell<UiStudioSharedState>>,
        cx: &mut Context<Self>,
    ) -> Self {
        Self {
            engine,
            overlay: Rc::new(RefCell::new(OverlayState::default())),
            trigger_bounds: new_trigger_bounds_map(),
            focus_handle: cx.focus_handle(),
            shared_surface: None,
            host_bounds: Rc::new(RefCell::new(Bounds::default())),
            preview_rect: Rc::new(RefCell::new(Bounds::default())),
            last_host_size: Rc::new(Cell::new((960, 540))),
            res_preset: StudioResolutionPreset::Res1280x720,
            dpi_scale: 1.0,
            scale_mode: 1, // ScaleToReferenceResolution
            backdrop: 0,
            debugger_visible: false,
            auto_reload: true,
            diagnostics_expanded: false,
            mock_drawer_expanded: false,
            shared,
            inspector_entity: None,
        }
    }

    pub fn set_inspector_entity(&mut self, ent: gpui::WeakEntity<UiInspectorPanel>) {
        self.inspector_entity = Some(ent);
    }

    fn notify_inspector(&self, cx: &mut gpui::App) {
        if let Some(weak) = &self.inspector_entity {
            if let Some(ent) = weak.upgrade() {
                ent.update(cx, |_, cx| cx.notify());
            }
        }
    }

    pub fn set_overlay(&mut self, overlay: Rc<RefCell<OverlayState>>) {
        self.overlay = overlay;
    }

    pub fn set_shared_surface(&mut self, surface: Option<WindowsSharedSurface>) {
        self.shared_surface = surface;
    }

    pub fn set_active_document_info(&mut self, label: String, base_dir: Option<PathBuf>) {
        let mut st = self.shared.borrow_mut();
        st.active_doc_label = label;
        st.active_base_dir = base_dir;
    }

    pub fn has_visualizer(&self) -> bool {
        let st = self.shared.borrow();
        st.picked.is_some() || st.inspect_mode
    }

    pub fn clear_visualizer(&mut self, cx: &mut Context<Self>) {
        {
            let mut st = self.shared.borrow_mut();
            st.picked = None;
            st.inspect_mode = false;
        }
        self.notify_inspector(cx);
        cx.notify();
    }

    pub fn take_manual_reload_requested(&self) -> bool {
        self.shared.borrow().manual_reload_requested.replace(false)
    }

    pub fn refresh_inspection_data(&mut self) {
        let dom = self.engine.borrow().ui_studio_dom_tree_json();
        let diags = self.engine.borrow().ui_studio_diagnostics_json();
        let mocks = self.engine.borrow().ui_studio_mock_bindings_json();
        let mut st = self.shared.borrow_mut();
        st.dom_tree = dom.as_array().cloned().unwrap_or_default();
        st.diagnostics = diags.as_array().cloned().unwrap_or_default();
        st.mock_bindings = mocks.as_array().cloned().unwrap_or_default();
    }

    pub fn push_settings(&self) {
        let (w, h) = self
            .res_preset
            .dimensions()
            .unwrap_or_else(|| self.last_host_size.get());
        self.engine.borrow().ui_studio_set_settings_json(&json!({
            "width": w.max(64),
            "height": h.max(64),
            "dpiScale": self.dpi_scale,
            "scaleMode": self.scale_mode,
            "backdrop": self.backdrop,
            "debuggerVisible": self.debugger_visible,
        }));
    }

    fn effective_preview_size(&self) -> (u32, u32) {
        self.res_preset
            .dimensions()
            .unwrap_or_else(|| self.last_host_size.get())
    }

    fn map_to_preview_coords(&self, pos: Point<Pixels>) -> (f32, f32, bool) {
        let r = *self.preview_rect.borrow();
        let rw = f32::from(r.size.width).max(1.0);
        let rh = f32::from(r.size.height).max(1.0);
        let rx = f32::from(pos.x) - f32::from(r.origin.x);
        let ry = f32::from(pos.y) - f32::from(r.origin.y);
        let inside = rx >= 0.0 && rx <= rw && ry >= 0.0 && ry <= rh;
        let (pw, ph) = self.effective_preview_size();
        let px_x = (rx / rw).clamp(0.0, 1.0) * pw as f32;
        let px_y = (ry / rh).clamp(0.0, 1.0) * ph as f32;
        (px_x, px_y, inside)
    }
}

/// Companion UI Inspector window (docked on the bottom-right next to Content Browser & Console)
/// housing DOM Tree and Computed Styles in a single window.
pub struct UiInspectorPanel {
    engine: Rc<RefCell<EngineBridge>>,
    shared: Rc<RefCell<UiStudioSharedState>>,
    pub active_tab: usize, // 0 = DOM Tree, 1 = Styles
    dom_scroll: ScrollHandle,
    styles_scroll: ScrollHandle,
    studio_entity: Option<gpui::WeakEntity<RmlUiStudioPanel>>,
}

impl UiInspectorPanel {
    pub fn new(
        engine: Rc<RefCell<EngineBridge>>,
        shared: Rc<RefCell<UiStudioSharedState>>,
        _cx: &mut Context<Self>,
    ) -> Self {
        Self {
            engine,
            shared,
            active_tab: 0,
            dom_scroll: ScrollHandle::new(),
            styles_scroll: ScrollHandle::new(),
            studio_entity: None,
        }
    }

    pub fn set_studio_entity(&mut self, ent: gpui::WeakEntity<RmlUiStudioPanel>) {
        self.studio_entity = Some(ent);
    }

    fn notify_studio(&self, cx: &mut gpui::App) {
        if let Some(weak) = &self.studio_entity {
            if let Some(ent) = weak.upgrade() {
                ent.update(cx, |_, cx| cx.notify());
            }
        }
    }

    fn render_dom_rows(&self, nodes: &[Value], depth: usize, cx: &mut Context<Self>) -> Vec<AnyElement> {
        let mut out = Vec::new();
        for (idx, node) in nodes.iter().enumerate() {
            let tag = node.get("tag").and_then(|v| v.as_str()).unwrap_or("div");
            let id_s = node.get("id").and_then(|v| v.as_str()).unwrap_or("");
            let cls = node.get("classes").and_then(|v| v.as_str()).unwrap_or("");
            let visible = node.get("visible").and_then(|v| v.as_bool()).unwrap_or(true);
            let label = if !id_s.is_empty() {
                format!("<{tag}#{id_s}>")
            } else if !cls.is_empty() {
                format!("<{tag}.{cls}>")
            } else {
                format!("<{tag}>")
            };
            let dims = node
                .get("bounds")
                .and_then(|v| v.as_array())
                .filter(|a| a.len() >= 4)
                .map(|a| {
                    format!(
                        "{:.0}×{:.0}",
                        a[2].as_f64().unwrap_or(0.0),
                        a[3].as_f64().unwrap_or(0.0)
                    )
                })
                .unwrap_or_default();
            let node_clone = node.clone();
            out.push(
                div()
                    .id(ElementId::Name(format!("ui-insp-dom-{depth}-{idx}").into()))
                    .h(px(20.0))
                    .pl(px(8.0 + depth as f32 * 12.0))
                    .pr_2()
                    .flex()
                    .items_center()
                    .justify_between()
                    .cursor_pointer()
                    .hover(|s| s.bg(c(SURFACE)))
                    .on_click(cx.listener(move |this, _, _, cx| {
                        this.shared.borrow_mut().picked = Some(node_clone.clone());
                        this.notify_studio(cx);
                        cx.notify();
                    }))
                    .child(
                        div()
                            .font_family(FONT_MONO)
                            .text_size(font_xs())
                            .text_color(c(if visible { TEXT_SECONDARY } else { TEXT_MUTED }))
                            .child(label),
                    )
                    .child(
                        div()
                            .font_family(FONT_MONO)
                            .text_size(font_xs())
                            .text_color(c(TEXT_MUTED))
                            .child(dims),
                    )
                    .into_any_element(),
            );
            if let Some(children) = node.get("children").and_then(|v| v.as_array()) {
                out.extend(self.render_dom_rows(children, depth + 1, cx));
            }
        }
        out
    }
}

impl gpui::Render for UiInspectorPanel {
    fn render(&mut self, _window: &mut Window, cx: &mut Context<Self>) -> impl IntoElement {
        let tab = self.active_tab;
        let (dom_snapshot, picked_snapshot, has_vis) = {
            let st = self.shared.borrow();
            (
                st.dom_tree.clone(),
                st.picked.clone(),
                st.picked.is_some() || st.inspect_mode,
            )
        };

        let body: AnyElement = if tab == 0 {
            let mut rows = self.render_dom_rows(&dom_snapshot, 0, cx);
            if rows.is_empty() {
                rows.push(
                    div()
                        .p_2()
                        .text_size(font_xs())
                        .text_color(c(TEXT_MUTED))
                        .child("DOM tree is empty. Open an .rml / .html file in Code Editor.")
                        .into_any_element(),
                );
            }
            scroll_area(
                "ui-insp-dom-scroll",
                &self.dom_scroll,
                AxisMode::Vertical,
                div().flex().flex_col().children(rows),
            )
            .into_any_element()
        } else {
            let content: AnyElement = if let Some(p) = &picked_snapshot {
                let tag = p.get("tag").and_then(|v| v.as_str()).unwrap_or("div");
                let id_s = p.get("id").and_then(|v| v.as_str()).unwrap_or("");
                let cls = p.get("classes").and_then(|v| v.as_str()).unwrap_or("");
                let header = format!(
                    "<{tag}{}{}>",
                    if id_s.is_empty() { String::new() } else { format!("#{id_s}") },
                    if cls.is_empty() { String::new() } else { format!(".{cls}") },
                );
                let mut kv_rows = vec![div()
                    .px_2()
                    .py_1()
                    .font_family(FONT_MONO)
                    .text_size(font_xs())
                    .text_color(c(ACCENT_WIDGET))
                    .child(header)
                    .into_any_element()];
                if let Some(b) = p.get("bounds").and_then(|v| v.as_array()).filter(|a| a.len() >= 4) {
                    kv_rows.push(
                        div()
                            .px_2()
                            .font_family(FONT_MONO)
                            .text_size(font_xs())
                            .text_color(c(TEXT_SECONDARY))
                            .child(format!(
                                "box: x={:.1}, y={:.1}, w={:.1}, h={:.1}",
                                b[0].as_f64().unwrap_or(0.0),
                                b[1].as_f64().unwrap_or(0.0),
                                b[2].as_f64().unwrap_or(0.0),
                                b[3].as_f64().unwrap_or(0.0),
                            ))
                            .into_any_element(),
                    );
                }
                if let Some(styles) = p.get("styles").and_then(|v| v.as_object()) {
                    for (k, v) in styles {
                        kv_rows.push(
                            div()
                                .px_2()
                                .flex()
                                .justify_between()
                                .gap_2()
                                .font_family(FONT_MONO)
                                .text_size(font_xs())
                                .child(div().text_color(c(TEXT_MUTED)).child(k.clone()))
                                .child(
                                    div()
                                        .text_color(c(TEXT))
                                        .child(v.as_str().unwrap_or("").to_string()),
                                )
                                .into_any_element(),
                        );
                    }
                }
                div().flex().flex_col().gap_0p5().children(kv_rows).into_any_element()
            } else {
                div()
                    .p_2()
                    .text_size(font_xs())
                    .text_color(c(TEXT_MUTED))
                    .child("Enable Inspect in UI Studio or click a node in DOM Tree.")
                    .into_any_element()
            };
            scroll_area(
                "ui-insp-styles-scroll",
                &self.styles_scroll,
                AxisMode::Vertical,
                content,
            )
            .into_any_element()
        };

        div()
            .id("ui-inspector-panel")
            .size_full()
            .flex()
            .flex_col()
            .bg(c(PANEL_BG))
            .font_family(FONT_UI)
            .child(
                div()
                    .h(px(26.0))
                    .px_2()
                    .bg(c(HEADER_BG))
                    .border_b_1()
                    .border_color(c(BORDER_SUBTLE))
                    .flex()
                    .items_center()
                    .justify_between()
                    .child(
                        div()
                            .flex()
                            .items_center()
                            .gap_1()
                            .child(
                                segmented_pill("ui-insp-tab-dom", "DOM Tree", None, tab == 0)
                                    .on_click(cx.listener(|this, _, _, cx| {
                                        this.active_tab = 0;
                                        let dom = this.engine.borrow().ui_studio_dom_tree_json();
                                        this.shared.borrow_mut().dom_tree =
                                            dom.as_array().cloned().unwrap_or_default();
                                        cx.notify();
                                    })),
                            )
                            .child(
                                segmented_pill("ui-insp-tab-styles", "Styles", None, tab == 1)
                                    .on_click(cx.listener(|this, _, _, cx| {
                                        this.active_tab = 1;
                                        cx.notify();
                                    })),
                            ),
                    )
                    .when(has_vis, |el| {
                        el.child(
                            ui_button(
                                "ui-insp-clear-hl",
                                "Hide Highlight",
                                ButtonVariant::Ghost,
                                ButtonSize::Xs,
                                None,
                            )
                            .on_click(cx.listener(|this, _, _, cx| {
                                {
                                    let mut st = this.shared.borrow_mut();
                                    st.picked = None;
                                    st.inspect_mode = false;
                                }
                                this.notify_studio(cx);
                                cx.notify();
                            })),
                        )
                    }),
            )
            .child(div().flex_1().min_h_0().child(body))
    }
}

impl gpui::Render for RmlUiStudioPanel {
    fn render(&mut self, window: &mut Window, cx: &mut Context<Self>) -> impl IntoElement {
        let view_res = cx.entity().clone();
        let view_dpi = cx.entity().clone();
        let view_scale = cx.entity().clone();
        let view_bg = cx.entity().clone();
        let tb_res = self.trigger_bounds.clone();
        let tb_dpi = self.trigger_bounds.clone();
        let tb_scale = self.trigger_bounds.clone();
        let tb_bg = self.trigger_bounds.clone();

        let scale_label = match self.scale_mode {
            0 => "Constant PX",
            2 => "Scale DP",
            _ => "Scale Ref",
        };
        let bg_label = match self.backdrop {
            1 => "Slate",
            2 => "Light",
            3 => "Mid",
            4 => "Checkerboard",
            5 => "Live Scene",
            _ => "Dark",
        };

        let host_bounds_ref = self.host_bounds.clone();
        let preview_rect_ref = self.preview_rect.clone();
        let last_host_size = self.last_host_size.clone();
        let (pw, ph) = self.effective_preview_size();

        // Compute highlight rectangle in preview-host local coords if an element is picked
        let picked_snap = self.shared.borrow().picked.clone();
        let highlight_el: Option<AnyElement> = picked_snap.as_ref().and_then(|p| {
            let b = p.get("bounds")?.as_array()?;
            if b.len() < 4 {
                return None;
            }
            let pr = *self.preview_rect.borrow();
            let hb = *self.host_bounds.borrow();
            let rw = f32::from(pr.size.width).max(1.0);
            let rh = f32::from(pr.size.height).max(1.0);
            let sx = rw / pw.max(1) as f32;
            let sy = rh / ph.max(1) as f32;
            let ox = (f32::from(pr.origin.x) - f32::from(hb.origin.x))
                + b[0].as_f64().unwrap_or(0.0) as f32 * sx;
            let oy = (f32::from(pr.origin.y) - f32::from(hb.origin.y))
                + b[1].as_f64().unwrap_or(0.0) as f32 * sy;
            let ow = (b[2].as_f64().unwrap_or(0.0) as f32 * sx).max(2.0);
            let oh = (b[3].as_f64().unwrap_or(0.0) as f32 * sy).max(2.0);
            let tag = p.get("tag").and_then(|v| v.as_str()).unwrap_or("div");
            let id_s = p.get("id").and_then(|v| v.as_str()).unwrap_or("");
            let tip = if id_s.is_empty() {
                format!("<{tag}> {:.0}×{:.0}", b[2].as_f64().unwrap_or(0.0), b[3].as_f64().unwrap_or(0.0))
            } else {
                format!("<{tag}#{id_s}> {:.0}×{:.0}", b[2].as_f64().unwrap_or(0.0), b[3].as_f64().unwrap_or(0.0))
            };
            Some(
                div()
                    .absolute()
                    .left(px(ox))
                    .top(px(oy))
                    .w(px(ow))
                    .h(px(oh))
                    .border_1()
                    .border_color(c(ACCENT_CAMERA))
                    .bg(c_alpha(ACCENT_CAMERA, 36))
                    .child(
                        div()
                            .absolute()
                            .top(px(-18.0))
                            .left(px(0.0))
                            .px_1()
                            .rounded(px(RADIUS_SM))
                            .bg(c(ACCENT_CAMERA))
                            .font_family(FONT_MONO)
                            .text_size(font_xs())
                            .whitespace_nowrap()
                            .text_color(c(BG))
                            .child(tip),
                    )
                    .into_any_element(),
            )
        });

        let surf_el: AnyElement = if let Some(shared) = self.shared_surface {
            surface(shared)
                .object_fit(ObjectFit::Contain)
                .size_full()
                .into_any_element()
        } else {
            div()
                .size_full()
                .flex()
                .items_center()
                .justify_center()
                .text_size(font_xs())
                .text_color(c(TEXT_MUTED))
                .child("Open an .rml / .html / .rcss file in Code Editor to preview live.")
                .into_any_element()
        };

        let inspect_mode = self.shared.borrow().inspect_mode;
        let _ = window;

        div()
            .id("rmlui-studio-panel")
            .track_focus(&self.focus_handle)
            .size_full()
            .flex()
            .flex_col()
            .bg(c(BG))
            .font_family(FONT_UI)
            // Controls toolbar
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
                    .gap_1p5()
                    .child(
                        div()
                            .flex()
                            .items_center()
                            .gap_1()
                            .child(ui_badge("Studio", None))
                            .child(
                                ui_combo_box(
                                    "uist-res-combo",
                                    self.res_preset.label(),
                                    None,
                                    false,
                                    None,
                                    "uist-res",
                                    tb_res,
                                )
                                .on_click(cx.listener(move |this, ev: &gpui::ClickEvent, _, cx| {
                                    let bounds = get_trigger_bounds(&this.trigger_bounds, "uist-res", ev.position());
                                    let items: Vec<MenuItem> = StudioResolutionPreset::ALL
                                        .iter()
                                        .map(|&p| {
                                            let v = view_res.clone();
                                            MenuItem::toggle(p.label(), this.res_preset == p, move |_, cx| {
                                                v.update(cx, |s, cx| {
                                                    s.res_preset = p;
                                                    s.push_settings();
                                                    s.refresh_inspection_data();
                                                    cx.notify();
                                                });
                                            })
                                        })
                                        .collect();
                                    this.overlay.borrow_mut().open_anchored_menu(bounds, PopoverPlacement::BottomStart, items);
                                    notify_overlay_views(cx);
                                    cx.notify();
                                })),
                            )
                            .child(
                                ui_combo_box(
                                    "uist-dpi-combo",
                                    format!("{:.2}x", self.dpi_scale),
                                    None,
                                    false,
                                    None,
                                    "uist-dpi",
                                    tb_dpi,
                                )
                                .on_click(cx.listener(move |this, ev: &gpui::ClickEvent, _, cx| {
                                    let bounds = get_trigger_bounds(&this.trigger_bounds, "uist-dpi", ev.position());
                                    let items: Vec<MenuItem> = [1.0f32, 1.25, 1.5, 2.0]
                                        .into_iter()
                                        .map(|dpi| {
                                            let v = view_dpi.clone();
                                            MenuItem::toggle(
                                                format!("{dpi:.2}x"),
                                                (this.dpi_scale - dpi).abs() < 0.01,
                                                move |_, cx| {
                                                    v.update(cx, |s, cx| {
                                                        s.dpi_scale = dpi;
                                                        s.push_settings();
                                                        cx.notify();
                                                    });
                                                },
                                            )
                                        })
                                        .collect();
                                    this.overlay.borrow_mut().open_anchored_menu(bounds, PopoverPlacement::BottomStart, items);
                                    notify_overlay_views(cx);
                                    cx.notify();
                                })),
                            )
                            .child(
                                ui_combo_box(
                                    "uist-scale-combo",
                                    scale_label,
                                    None,
                                    false,
                                    None,
                                    "uist-scale",
                                    tb_scale,
                                )
                                .on_click(cx.listener(move |this, ev: &gpui::ClickEvent, _, cx| {
                                    let bounds = get_trigger_bounds(&this.trigger_bounds, "uist-scale", ev.position());
                                    let items = [(0, "Constant PX"), (1, "Scale Ref"), (2, "Scale DP")]
                                        .into_iter()
                                        .map(|(m, lbl)| {
                                            let v = view_scale.clone();
                                            MenuItem::toggle(lbl, this.scale_mode == m, move |_, cx| {
                                                v.update(cx, |s, cx| {
                                                    s.scale_mode = m;
                                                    s.push_settings();
                                                    cx.notify();
                                                });
                                            })
                                        })
                                        .collect();
                                    this.overlay.borrow_mut().open_anchored_menu(bounds, PopoverPlacement::BottomStart, items);
                                    notify_overlay_views(cx);
                                    cx.notify();
                                })),
                            )
                            .child(
                                ui_combo_box(
                                    "uist-bg-combo",
                                    bg_label,
                                    None,
                                    false,
                                    None,
                                    "uist-bg",
                                    tb_bg,
                                )
                                .on_click(cx.listener(move |this, ev: &gpui::ClickEvent, _, cx| {
                                    let bounds = get_trigger_bounds(&this.trigger_bounds, "uist-bg", ev.position());
                                    let items = [
                                        (0, "Dark"),
                                        (1, "Slate"),
                                        (2, "Light"),
                                        (3, "Mid"),
                                        (4, "Checkerboard"),
                                        (5, "Live Scene"),
                                    ]
                                        .into_iter()
                                        .map(|(b, lbl)| {
                                            let v = view_bg.clone();
                                            MenuItem::toggle(lbl, this.backdrop == b, move |_, cx| {
                                                v.update(cx, |s, cx| {
                                                    s.backdrop = b;
                                                    s.push_settings();
                                                    cx.notify();
                                                });
                                            })
                                        })
                                        .collect();
                                    this.overlay.borrow_mut().open_anchored_menu(bounds, PopoverPlacement::BottomStart, items);
                                    notify_overlay_views(cx);
                                    cx.notify();
                                })),
                            ),
                    )
                    .child(
                        div()
                            .flex()
                            .items_center()
                            .gap_1()
                            .child(
                                segmented_pill(
                                    "uist-inspect",
                                    "Inspect",
                                    Some(Icon::Crosshair),
                                    inspect_mode,
                                )
                                .on_click(cx.listener(|this, _, _, cx| {
                                    let next = {
                                        let mut st = this.shared.borrow_mut();
                                        st.inspect_mode = !st.inspect_mode;
                                        st.inspect_mode
                                    };
                                    if next {
                                        this.refresh_inspection_data();
                                    }
                                    this.notify_inspector(cx);
                                    cx.notify();
                                })),
                            )
                            .child(
                                segmented_pill(
                                    "uist-dbg",
                                    "Debugger",
                                    Some(Icon::Bug),
                                    self.debugger_visible,
                                )
                                .on_click(cx.listener(|this, _, _, cx| {
                                    this.debugger_visible = !this.debugger_visible;
                                    this.push_settings();
                                    cx.notify();
                                })),
                            )
                            .child(
                                segmented_pill(
                                    "uist-auto",
                                    "Auto",
                                    None,
                                    self.auto_reload,
                                )
                                .on_click(cx.listener(|this, _, _, cx| {
                                    this.auto_reload = !this.auto_reload;
                                    cx.notify();
                                })),
                            )
                            .child(
                                ui_button(
                                    "uist-reload",
                                    "Reload",
                                    ButtonVariant::Secondary,
                                    ButtonSize::Xs,
                                    Some(Icon::RefreshCw),
                                )
                                .on_click(cx.listener(|this, _, _, cx| {
                                    // Defer reload to EditorWorkspace::tick_frame to avoid re-entrant Entity::update crash.
                                    this.shared.borrow().manual_reload_requested.set(true);
                                    cx.notify();
                                })),
                            ),
                    ),
            )
            // Interactive preview surface + element highlight overlay
            .child(
                div()
                    .id("uist-preview-host")
                    .relative()
                    .flex_1()
                    .min_h_0()
                    .w_full()
                    .bg(c(PANEL_BG))
                    .overflow_hidden()
                    .on_mouse_move(cx.listener(|this, ev: &MouseMoveEvent, _, cx| {
                        let (px_x, px_y, inside) = this.map_to_preview_coords(ev.position);
                        let inspecting = this.shared.borrow().inspect_mode;
                        if inspecting && inside {
                            let picked = this.engine.borrow().ui_studio_pick_element_json(px_x, px_y);
                            if picked.get("found").and_then(|v| v.as_bool()) == Some(true) {
                                this.shared.borrow_mut().picked = Some(picked);
                                this.notify_inspector(cx);
                                cx.notify();
                            }
                        } else {
                            this.engine.borrow().ui_studio_inject_mouse_move(px_x, px_y, inside);
                        }
                    }))
                    .on_mouse_down(
                        MouseButton::Left,
                        cx.listener(|this, ev: &MouseDownEvent, window, cx| {
                            window.focus(&this.focus_handle, cx);
                            let (px_x, px_y, inside) = this.map_to_preview_coords(ev.position);
                            if !inside {
                                return;
                            }
                            let inspecting = this.shared.borrow().inspect_mode;
                            if inspecting {
                                let picked = this.engine.borrow().ui_studio_pick_element_json(px_x, px_y);
                                if picked.get("found").and_then(|v| v.as_bool()) == Some(true) {
                                    this.shared.borrow_mut().picked = Some(picked);
                                    this.notify_inspector(cx);
                                }
                                cx.notify();
                            } else {
                                let _ = this.engine.borrow().ui_studio_inject_mouse_button(0, true, px_x, px_y);
                                cx.notify();
                            }
                        }),
                    )
                    .on_mouse_up(
                        MouseButton::Left,
                        cx.listener(|this, ev: &MouseUpEvent, _, cx| {
                            let inspecting = this.shared.borrow().inspect_mode;
                            if !inspecting {
                                let (px_x, px_y, _) = this.map_to_preview_coords(ev.position);
                                let _ = this.engine.borrow().ui_studio_inject_mouse_button(0, false, px_x, px_y);
                                cx.notify();
                            }
                        }),
                    )
                    .on_scroll(cx.listener(|this, ev: &ScrollEvent, _, _| {
                        let d = ev.delta.pixel_delta(px(20.0));
                        let _ = this.engine.borrow().ui_studio_inject_mouse_wheel(f32::from(d.x) * 0.05, f32::from(d.y) * 0.05);
                    }))
                    .child(surf_el)
                    .when_some(highlight_el, |el, hl| el.child(hl))
                    .child(
                        gpui::canvas(
                            move |bounds, _, _| bounds,
                            move |bounds, _, _, _| {
                                *host_bounds_ref.borrow_mut() = bounds;
                                let hw = f32::from(bounds.size.width).max(64.0);
                                let hh = f32::from(bounds.size.height).max(64.0);
                                last_host_size.set((hw.round() as u32, hh.round() as u32));
                                let aspect = pw.max(1) as f32 / ph.max(1) as f32;
                                let (rw, rh) = if (hw / hh) > aspect {
                                    (hh * aspect, hh)
                                } else {
                                    (hw, hw / aspect)
                                };
                                let ox = f32::from(bounds.origin.x) + (hw - rw) * 0.5;
                                let oy = f32::from(bounds.origin.y) + (hh - rh) * 0.5;
                                *preview_rect_ref.borrow_mut() = Bounds::new(
                                    gpui::point(px(ox), px(oy)),
                                    gpui::size(px(rw), px(rh)),
                                );
                            },
                        )
                        .absolute()
                        .inset_0(),
                    ),
            )
            // Collapsible monochrome Data Model Mock drawer
            .child({
                let mocks = self.shared.borrow().mock_bindings.clone();
                let mcount = mocks.len();
                let m_expanded = self.mock_drawer_expanded;
                let eng_mock = self.engine.clone();
                let shared_mock = self.shared.clone();
                div()
                    .w_full()
                    .border_t_1()
                    .border_color(c(BORDER_SUBTLE))
                    .bg(c(HEADER_BG))
                    .flex()
                    .flex_col()
                    .child(
                        div()
                            .id("uist-mock-toggle")
                            .h(px(22.0))
                            .px_2()
                            .flex()
                            .items_center()
                            .justify_between()
                            .cursor_pointer()
                            .hover(|s| s.bg(c(SURFACE)))
                            .on_click(cx.listener(|this, _, _, cx| {
                                this.mock_drawer_expanded = !this.mock_drawer_expanded;
                                this.refresh_inspection_data();
                                cx.notify();
                            }))
                            .child(
                                div()
                                    .flex()
                                    .items_center()
                                    .gap_1p5()
                                    .text_size(font_xs())
                                    .text_color(c(TEXT_SECONDARY))
                                    .child(format!("Data Model Mock ({mcount})")),
                            )
                            .child(
                                div()
                                    .text_size(font_xs())
                                    .text_color(c(TEXT_MUTED))
                                    .child(if m_expanded { "Hide" } else { "Show" }),
                            ),
                    )
                    .when(m_expanded, |el| {
                        let mut list = div()
                            .w_full()
                            .max_h(px(140.0))
                            .overflow_hidden()
                            .px_2()
                            .py_1()
                            .flex()
                            .flex_col()
                            .gap_1()
                            .bg(c(BG));
                        if mocks.is_empty() {
                            list = list.child(
                                div()
                                    .text_size(font_xs())
                                    .text_color(c(TEXT_MUTED))
                                    .child("No {{var}} or data-value bindings found."),
                            );
                        } else {
                            for (idx, item) in mocks.iter().take(16).enumerate() {
                                let model = item.get("model").and_then(|v| v.as_str()).unwrap_or("hud").to_string();
                                let key = item.get("key").and_then(|v| v.as_str()).unwrap_or("").to_string();
                                let kind = item.get("kind").and_then(|v| v.as_str()).unwrap_or("string").to_string();
                                let label = format!("{model}.{key}");
                                let eng_c = eng_mock.clone();
                                let sh_c = shared_mock.clone();
                                let m_c = model.clone();
                                let k_c = key.clone();
                                let ctrl: AnyElement = match kind.as_str() {
                                    "bool" => {
                                        let cur = item.get("value").and_then(|v| v.as_bool()).unwrap_or(false);
                                        ui_switch(ElementId::Name(format!("uist-mk-{idx}").into()), cur, move |_, cx| {
                                            let next = !cur;
                                            eng_c.borrow().ui_studio_set_mock_value(&json!({
                                                "model": m_c, "key": k_c, "type": "bool", "value": next
                                            }));
                                            let m_list = eng_c.borrow().ui_studio_mock_bindings_json();
                                            sh_c.borrow_mut().mock_bindings = m_list.as_array().cloned().unwrap_or_default();
                                            cx.refresh_windows();
                                        })
                                    }
                                    "float" => {
                                        let cur = item.get("value").and_then(|v| v.as_f64()).unwrap_or(0.0) as f32;
                                        ui_drag_number(
                                            format!("uist-mk-{idx}"),
                                            cur,
                                            1.0,
                                            -10000.0,
                                            10000.0,
                                            "",
                                            Some(88.0),
                                            false,
                                            move |next, cx| {
                                                eng_c.borrow().ui_studio_set_mock_value(&json!({
                                                    "model": m_c, "key": k_c, "type": "float", "value": next
                                                }));
                                                let m_list = eng_c.borrow().ui_studio_mock_bindings_json();
                                                sh_c.borrow_mut().mock_bindings = m_list.as_array().cloned().unwrap_or_default();
                                                cx.refresh_windows();
                                            },
                                        )
                                    }
                                    _ => {
                                        let cur = item.get("value").and_then(|v| v.as_str()).unwrap_or("").to_string();
                                        ui_button(
                                            ElementId::Name(format!("uist-mk-{idx}").into()),
                                            if cur.is_empty() { "Set 100".to_string() } else { cur.clone() },
                                            ButtonVariant::Secondary,
                                            ButtonSize::Xs,
                                            None,
                                        )
                                        .on_click(move |_, _, cx| {
                                            eng_c.borrow().ui_studio_set_mock_value(&json!({
                                                "model": m_c, "key": k_c, "type": "float", "value": 100.0
                                            }));
                                            let m_list = eng_c.borrow().ui_studio_mock_bindings_json();
                                            sh_c.borrow_mut().mock_bindings = m_list.as_array().cloned().unwrap_or_default();
                                            cx.refresh_windows();
                                        })
                                        .into_any_element()
                                    }
                                };
                                list = list.child(
                                    div()
                                        .h(px(22.0))
                                        .flex()
                                        .items_center()
                                        .justify_between()
                                        .gap_2()
                                        .text_size(font_xs())
                                        .child(div().text_color(c(TEXT_MUTED)).truncate().child(label))
                                        .child(ctrl),
                                );
                            }
                        }
                        el.child(list)
                    })
            })
            // Collapsible monochrome diagnostics drawer
            .child({
                let diags = self.shared.borrow().diagnostics.clone();
                let count = diags.len();
                let expanded = self.diagnostics_expanded;
                div()
                    .w_full()
                    .border_t_1()
                    .border_color(c(BORDER_SUBTLE))
                    .bg(c(HEADER_BG))
                    .flex()
                    .flex_col()
                    .child(
                        div()
                            .id("uist-diag-toggle")
                            .h(px(22.0))
                            .px_2()
                            .flex()
                            .items_center()
                            .justify_between()
                            .cursor_pointer()
                            .hover(|s| s.bg(c(SURFACE)))
                            .on_click(cx.listener(|this, _, _, cx| {
                                this.diagnostics_expanded = !this.diagnostics_expanded;
                                this.refresh_inspection_data();
                                cx.notify();
                            }))
                            .child(
                                div()
                                    .flex()
                                    .items_center()
                                    .gap_1p5()
                                    .text_size(font_xs())
                                    .text_color(c(TEXT_SECONDARY))
                                    .child(format!("Diagnostics ({count})")),
                            )
                            .child(
                                div()
                                    .text_size(font_xs())
                                    .text_color(c(TEXT_MUTED))
                                    .child(if expanded { "Hide" } else { "Show" }),
                            ),
                    )
                    .when(expanded, |el| {
                        let mut list = div()
                            .w_full()
                            .max_h(px(140.0))
                            .overflow_hidden()
                            .px_2()
                            .py_1()
                            .flex()
                            .flex_col()
                            .gap_0p5()
                            .bg(c(BG));
                        if diags.is_empty() {
                            list = list.child(
                                div()
                                    .text_size(font_xs())
                                    .text_color(c(TEXT_MUTED))
                                    .child("No RmlUi diagnostics."),
                            );
                        } else {
                            for (idx, d) in diags.iter().rev().take(24).enumerate() {
                                let sev = d.get("level").or_else(|| d.get("severity")).and_then(|v| v.as_str()).unwrap_or("info");
                                let msg = d.get("message").and_then(|v| v.as_str()).unwrap_or("");
                                let file = d.get("file").and_then(|v| v.as_str()).unwrap_or("").to_string();
                                let file_click = file.clone();
                                let line = d.get("line").and_then(|v| v.as_u64()).unwrap_or(0) as u32;
                                let sh_jump = self.shared.clone();
                                list = list.child(
                                    div()
                                        .id(ElementId::Name(format!("uist-diag-row-{idx}").into()))
                                        .cursor_pointer()
                                        .hover(|s| s.bg(c(SURFACE)))
                                        .px_1()
                                        .rounded(px(RADIUS_SM))
                                        .text_size(font_xs())
                                        .font_family(FONT_MONO)
                                        .text_color(c(if sev.eq_ignore_ascii_case("error") { TEXT } else { TEXT_SECONDARY }))
                                        .on_click(move |_, _, _| {
                                            if !file_click.is_empty() {
                                                sh_jump.borrow_mut().pending_diagnostic_jump = Some((file_click.clone(), line));
                                            }
                                        })
                                        .child(if line > 0 {
                                            format!("[{sev}] {msg} ({file}:{line})")
                                        } else {
                                            format!("[{sev}] {msg}")
                                        }),
                                );
                            }
                        }
                        el.child(list)
                    })
            })
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn resolution_presets_report_expected_dimensions() {
        assert_eq!(StudioResolutionPreset::Fit.dimensions(), None);
        assert_eq!(StudioResolutionPreset::Res1920x1080.dimensions(), Some((1920, 1080)));
        assert_eq!(StudioResolutionPreset::Res1280x720.dimensions(), Some((1280, 720)));
        assert_eq!(StudioResolutionPreset::Res390x844.dimensions(), Some((390, 844)));
    }

    #[test]
    fn converts_css_px_to_dp_preserving_one_px_borders_and_comments() {
        let src = "/* 12px comment */ .btn { padding: 6px 12px; border: 1px solid #fff; font-size: 14.5px; }";
        let out = convert_css_px_to_dp(src, true);
        assert!(out.contains("/* 12px comment */"));
        assert!(out.contains("padding: 6dp 12dp;"));
        assert!(out.contains("border: 1px solid #fff;"));
        assert!(out.contains("font-size: 14.5dp;"));
    }

    #[test]
    fn finds_linked_stylesheet_href_in_rml_and_html() {
        let rml = r#"<rml><head><link type="text/rcss" href="TacticalGymHUD.rcss"/></head></rml>"#;
        assert_eq!(
            find_linked_stylesheet_href(rml),
            Some("TacticalGymHUD.rcss".to_string())
        );
        let html = r#"<html><head><link rel="stylesheet" href='styles/hud.css'></head></html>"#;
        assert_eq!(
            find_linked_stylesheet_href(html),
            Some("styles/hud.css".to_string())
        );
    }
}
