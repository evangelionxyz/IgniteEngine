use std::cell::RefCell;
use std::collections::HashSet;
use std::path::PathBuf;
use std::rc::Rc;

use gpui::{
    AnyElement, Context, IntoElement, MouseButton, MouseDownEvent, MouseMoveEvent, MouseUpEvent,
    ParentElement, Styled, Window, div, prelude::*, px,
};
use serde_json::Value;

use crate::engine::{
    ADDABLE_COMPONENTS, EngineBridge, HierarchyNodeJson, comp_type_from_str,
};
use crate::theme::{
    BORDER, BTN_BG, BTN_HOVER, DANGER_BG, DANGER_HOVER, DANGER_TEXT, HEADER_BG, INPUT_BG,
    PANEL_BG, PANEL_HEADER_H, POPOVER_BG, PRIMARY_BG, PRIMARY_FG, SURFACE, TEXT, TEXT_MUTED,
    TEXT_SECONDARY, c, font_md, font_sm, font_xs,
};

#[derive(Clone, Debug, PartialEq, Eq)]
pub enum InspectorTarget {
    None,
    Entity(u64),
    Asset(PathBuf),
}

struct ActiveScrub {
    start_x: f32,
    start_val: f32,
    step: f32,
    apply: Rc<dyn Fn(f32)>,
}

pub struct InspectorPanel {
    engine: Rc<RefCell<EngineBridge>>,
    inspector_target: Rc<RefCell<InspectorTarget>>,
    collapsed_components: HashSet<String>,
    show_add_component: bool,
    active_scrub: Option<ActiveScrub>,
}

impl InspectorPanel {
    pub fn new(
        engine: Rc<RefCell<EngineBridge>>,
        inspector_target: Rc<RefCell<InspectorTarget>>,
    ) -> Self {
        Self {
            engine,
            inspector_target,
            collapsed_components: HashSet::new(),
            show_add_component: false,
            active_scrub: None,
        }
    }

    pub fn render_panel(
        &mut self,
        selected_entity: Option<&HierarchyNodeJson>,
        _window: &mut Window,
        cx: &mut Context<Self>,
    ) -> impl IntoElement {
        let target = self.inspector_target.borrow().clone();

        let body: AnyElement = match (&target, selected_entity) {
            (InspectorTarget::Asset(path), _) => self.render_asset_inspector(path, cx),
            (_, Some(node)) => self.render_entity_inspector(node, cx),
            _ => div()
                .p_3()
                .text_size(font_xs())
                .text_color(c(TEXT_MUTED))
                .child("Select an entity or asset to inspect.")
                .into_any_element(),
        };

        let header_subtitle = match (&target, selected_entity) {
            (InspectorTarget::Asset(_), _) => "Asset",
            (_, Some(_)) => "Entity",
            _ => "Empty",
        };

        div()
            .id("inspector-root")
            .relative()
            .flex()
            .flex_col()
            .size_full()
            .bg(c(PANEL_BG))
            .on_mouse_move(cx.listener(|this, ev: &MouseMoveEvent, _, cx| {
                if let Some(scrub) = &this.active_scrub {
                    let dx = f32::from(ev.position.x) - scrub.start_x;
                    let val = scrub.start_val + dx * scrub.step;
                    (scrub.apply)(val);
                    cx.notify();
                }
            }))
            .on_mouse_up(
                MouseButton::Left,
                cx.listener(|this, _: &MouseUpEvent, _, _| {
                    this.active_scrub = None;
                }),
            )
            .child(
                div()
                    .flex()
                    .items_center()
                    .justify_between()
                    .h(px(PANEL_HEADER_H))
                    .px_2p5()
                    .bg(c(HEADER_BG))
                    .border_b_1()
                    .border_color(c(BORDER))
                    .child(
                        div()
                            .text_size(font_sm())
                            .font_weight(gpui::FontWeight::SEMIBOLD)
                            .text_color(c(TEXT))
                            .child("Inspector"),
                    )
                    .child(
                        div()
                            .text_size(font_xs())
                            .text_color(c(TEXT_MUTED))
                            .child(header_subtitle),
                    ),
            )
            .child(
                div()
                    .id("inspector-scroll")
                    .flex_1()
                    .min_h_0()
                    .overflow_y_scroll()
                    .child(body),
            )
    }

    fn render_asset_inspector(&self, path: &PathBuf, cx: &mut Context<Self>) -> AnyElement {
        let name = path
            .file_name()
            .map(|s| s.to_string_lossy().into_owned())
            .unwrap_or_else(|| path.to_string_lossy().into_owned());
        let ext = path
            .extension()
            .map(|s| s.to_string_lossy().to_ascii_lowercase())
            .unwrap_or_default();
        let is_dir = path.is_dir();
        let size_str = if is_dir {
            "Directory".to_string()
        } else if let Ok(meta) = std::fs::metadata(path) {
            let bytes = meta.len();
            if bytes >= 1024 * 1024 {
                format!("{:.2} MB", bytes as f64 / (1024.0 * 1024.0))
            } else if bytes >= 1024 {
                format!("{:.1} KB", bytes as f64 / 1024.0)
            } else {
                format!("{bytes} B")
            }
        } else {
            "Unknown".to_string()
        };

        let type_label = if is_dir {
            "Folder"
        } else {
            match ext.as_str() {
                "ixscene" => "Scene",
                "ixmat" => "Material",
                "ixmesh" | "fbx" | "gltf" | "glb" | "obj" => "Mesh",
                "ixprefab" => "Prefab",
                "lua" => "Lua Script",
                "cs" => "C# Script",
                "png" | "jpg" | "jpeg" | "tga" | "hdr" | "exr" => "Texture",
                "wav" | "ogg" | "mp3" => "Audio",
                _ => "Asset",
            }
        };

        let path_str = path.to_string_lossy().into_owned();
        let open_path = path_str.clone();

        div()
            .p_2()
            .flex()
            .flex_col()
            .gap_2()
            .child(
                div()
                    .p_2()
                    .bg(c(SURFACE))
                    .border_1()
                    .border_color(c(BORDER))
                    .flex()
                    .flex_col()
                    .gap_1()
                    .child(
                        div()
                            .flex()
                            .items_center()
                            .justify_between()
                            .child(
                                div()
                                    .text_size(font_md())
                                    .font_weight(gpui::FontWeight::SEMIBOLD)
                                    .text_color(c(TEXT))
                                    .truncate()
                                    .child(name),
                            )
                            .child(
                                div()
                                    .px_1p5()
                                    .py_0p5()
                                    .bg(c(BTN_BG))
                                    .border_1()
                                    .border_color(c(BORDER))
                                    .text_size(font_xs())
                                    .text_color(c(TEXT_SECONDARY))
                                    .child(type_label),
                            ),
                    )
                    .child(
                        div()
                            .text_size(font_xs())
                            .text_color(c(TEXT_MUTED))
                            .child(format!("Size: {size_str}")),
                    )
                    .child(
                        div()
                            .text_size(font_xs())
                            .text_color(c(TEXT_MUTED))
                            .child(path_str),
                    ),
            )
            .when(ext == "ixscene", |this| {
                this.child(
                    div()
                        .id("inspector-open-scene")
                        .h(px(22.0))
                        .px_2()
                        .flex()
                        .items_center()
                        .justify_center()
                        .bg(c(PRIMARY_BG))
                        .text_color(c(PRIMARY_FG))
                        .text_size(font_xs())
                        .font_weight(gpui::FontWeight::SEMIBOLD)
                        .cursor_pointer()
                        .on_click(cx.listener(move |this, _, _, cx| {
                            this.engine.borrow_mut().scene_open(&open_path);
                            *this.inspector_target.borrow_mut() = InspectorTarget::None;
                            cx.notify();
                        }))
                        .child("Open Scene"),
                )
            })
            .into_any_element()
    }

    fn render_entity_inspector(
        &self,
        node: &HierarchyNodeJson,
        cx: &mut Context<Self>,
    ) -> AnyElement {
        let uuid = node.raw_id;
        let is_active = node.is_active;
        let name = if node.name.is_empty() {
            format!("Entity {uuid}")
        } else {
            node.name.clone()
        };

        div()
            .p_2()
            .flex()
            .flex_col()
            .gap_2()
            // Entity header card
            .child(
                div()
                    .p_2()
                    .bg(c(SURFACE))
                    .border_1()
                    .border_color(c(BORDER))
                    .flex()
                    .flex_col()
                    .gap_1p5()
                    .child(
                        div()
                            .flex()
                            .items_center()
                            .justify_between()
                            .gap_2()
                            .child(
                                div()
                                    .flex()
                                    .flex_col()
                                    .min_w_0()
                                    .child(
                                        div()
                                            .text_size(font_md())
                                            .font_weight(gpui::FontWeight::SEMIBOLD)
                                            .text_color(c(TEXT))
                                            .truncate()
                                            .child(name),
                                    )
                                    .child(
                                        div()
                                            .text_size(font_xs())
                                            .text_color(c(TEXT_MUTED))
                                            .child(format!("UUID: {uuid}")),
                                    ),
                            )
                            .child(
                                div()
                                    .id("inspector-active-toggle")
                                    .h(px(20.0))
                                    .px_2()
                                    .flex()
                                    .items_center()
                                    .text_size(font_xs())
                                    .cursor_pointer()
                                    .bg(c(if is_active { PRIMARY_BG } else { BTN_BG }))
                                    .border_1()
                                    .border_color(c(BORDER))
                                    .text_color(c(if is_active {
                                        PRIMARY_FG
                                    } else {
                                        TEXT_MUTED
                                    }))
                                    .on_click(cx.listener(move |this, _, _, cx| {
                                        this.engine.borrow().set_entity_active(uuid, !is_active);
                                        cx.notify();
                                    }))
                                    .child(if is_active { "Active" } else { "Hidden" }),
                            ),
                    )
                    .child(
                        div()
                            .flex()
                            .gap_1()
                            .child(
                                div()
                                    .id("inspector-add-comp-btn")
                                    .flex_1()
                                    .h(px(20.0))
                                    .flex()
                                    .items_center()
                                    .justify_center()
                                    .text_size(font_xs())
                                    .cursor_pointer()
                                    .bg(c(BTN_BG))
                                    .border_1()
                                    .border_color(c(BORDER))
                                    .text_color(c(TEXT_SECONDARY))
                                    .hover(|s| s.bg(c(BTN_HOVER)).text_color(c(TEXT)))
                                    .on_click(cx.listener(|this, _, _, cx| {
                                        this.show_add_component = !this.show_add_component;
                                        cx.notify();
                                    }))
                                    .child("+ Component"),
                            )
                            .child(
                                div()
                                    .id("inspector-dup-btn")
                                    .h(px(20.0))
                                    .px_2()
                                    .flex()
                                    .items_center()
                                    .text_size(font_xs())
                                    .cursor_pointer()
                                    .bg(c(BTN_BG))
                                    .border_1()
                                    .border_color(c(BORDER))
                                    .text_color(c(TEXT_SECONDARY))
                                    .hover(|s| s.bg(c(BTN_HOVER)).text_color(c(TEXT)))
                                    .on_click(cx.listener(move |this, _, _, cx| {
                                        if let Some(new_id) =
                                            this.engine.borrow_mut().duplicate_entity(uuid)
                                        {
                                            *this.inspector_target.borrow_mut() =
                                                InspectorTarget::Entity(new_id);
                                        }
                                        cx.notify();
                                    }))
                                    .child("Dup"),
                            )
                            .child(
                                div()
                                    .id("inspector-del-btn")
                                    .h(px(20.0))
                                    .px_2()
                                    .flex()
                                    .items_center()
                                    .text_size(font_xs())
                                    .cursor_pointer()
                                    .bg(c(DANGER_BG))
                                    .border_1()
                                    .border_color(c(BORDER))
                                    .text_color(c(DANGER_TEXT))
                                    .hover(|s| s.bg(c(DANGER_HOVER)))
                                    .on_click(cx.listener(move |this, _, _, cx| {
                                        if this.engine.borrow_mut().delete_entity(uuid) {
                                            *this.inspector_target.borrow_mut() =
                                                InspectorTarget::None;
                                        }
                                        cx.notify();
                                    }))
                                    .child("Del"),
                            ),
                    ),
            )
            // Add Component picker list
            .when(self.show_add_component, |this| {
                this.child(
                    div()
                        .p_1()
                        .bg(c(POPOVER_BG))
                        .border_1()
                        .border_color(c(BORDER))
                        .flex()
                        .flex_wrap()
                        .gap_1()
                        .children(ADDABLE_COMPONENTS.iter().enumerate().map(
                            |(idx, (label, comp_id))| {
                                let cid = *comp_id;
                                div()
                                    .id(("add-comp-item", idx))
                                    .h(px(19.0))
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
                                    .on_click(cx.listener(move |this, _, _, cx| {
                                        this.engine.borrow().add_component(uuid, cid);
                                        this.show_add_component = false;
                                        cx.notify();
                                    }))
                                    .child(*label)
                            },
                        )),
                )
            })
            // Component cards
            .children(node.components.iter().enumerate().map(|(idx, comp)| {
                self.render_component_card(uuid, idx, comp, cx)
            }))
            .into_any_element()
    }

    fn render_component_card(
        &self,
        uuid: u64,
        idx: usize,
        comp: &Value,
        cx: &mut Context<Self>,
    ) -> AnyElement {
        let comp_type = comp.get("type").and_then(|v| v.as_str()).unwrap_or("Unknown");
        let display_name = comp
            .get("displayName")
            .and_then(|v| v.as_str())
            .unwrap_or(comp_type)
            .to_string();
        let collapse_key = format!("{uuid}:{comp_type}");
        let is_collapsed = self.collapsed_components.contains(&collapse_key);
        let can_remove = comp_type != "Transform" && comp_type_from_str(comp_type).is_some();
        let comp_type_id = comp_type_from_str(comp_type).unwrap_or(0);

        div()
            .bg(c(SURFACE))
            .border_1()
            .border_color(c(BORDER))
            .flex()
            .flex_col()
            .child(
                div()
                    .id(("comp-hdr", idx))
                    .h(px(22.0))
                    .px_2()
                    .bg(c(HEADER_BG))
                    .border_b_1()
                    .border_color(c(BORDER))
                    .flex()
                    .items_center()
                    .justify_between()
                    .cursor_pointer()
                    .on_click(cx.listener({
                        let key = collapse_key.clone();
                        move |this, _, _, cx| {
                            if !this.collapsed_components.remove(&key) {
                                this.collapsed_components.insert(key.clone());
                            }
                            cx.notify();
                        }
                    }))
                    .child(
                        div()
                            .flex()
                            .items_center()
                            .gap_1p5()
                            .text_size(font_sm())
                            .font_weight(gpui::FontWeight::MEDIUM)
                            .text_color(c(TEXT))
                            .child(
                                div()
                                    .text_size(font_xs())
                                    .text_color(c(TEXT_MUTED))
                                    .child(if is_collapsed { ">" } else { "v" }),
                            )
                            .child(display_name),
                    )
                    .when(can_remove, |this| {
                        this.child(
                            div()
                                .id(("comp-remove", idx))
                                .w(px(16.0))
                                .h(px(16.0))
                                .flex()
                                .items_center()
                                .justify_center()
                                .text_size(font_xs())
                                .text_color(c(TEXT_MUTED))
                                .hover(|s| s.bg(c(DANGER_BG)).text_color(c(DANGER_TEXT)))
                                .on_click(cx.listener(move |this, _, _, cx| {
                                    this.engine.borrow().remove_component(uuid, comp_type_id);
                                    cx.notify();
                                }))
                                .child("x"),
                        )
                    }),
            )
            .when(!is_collapsed, |this| {
                this.child(
                    div()
                        .p_2()
                        .flex()
                        .flex_col()
                        .gap_1p5()
                        .child(self.render_component_body(uuid, comp_type, comp, cx)),
                )
            })
            .into_any_element()
    }

    fn render_component_body(
        &self,
        uuid: u64,
        comp_type: &str,
        comp: &Value,
        cx: &mut Context<Self>,
    ) -> AnyElement {
        match comp_type {
            "Transform" => {
                let pos = json_vec3(comp, "position", [0.0, 0.0, 0.0]);
                let rot = json_vec3(comp, "rotation", [0.0, 0.0, 0.0]);
                let scale = json_vec3(comp, "scale", [1.0, 1.0, 1.0]);
                let eng = self.engine.clone();
                div()
                    .flex()
                    .flex_col()
                    .gap_1p5()
                    .child(self.vec3_scrub("Position", "tr_p", pos, 0.05, cx, {
                        let eng = eng.clone();
                        move |v| {
                            eng.borrow().set_entity_transform(uuid, v, rot, scale);
                        }
                    }))
                    .child(self.vec3_scrub("Rotation", "tr_r", rot, 0.5, cx, {
                        let eng = eng.clone();
                        move |v| {
                            eng.borrow().set_entity_transform(uuid, pos, v, scale);
                        }
                    }))
                    .child(self.vec3_scrub("Scale", "tr_s", scale, 0.02, cx, {
                        let eng = eng.clone();
                        move |v| {
                            eng.borrow().set_entity_transform(uuid, pos, rot, v);
                        }
                    }))
                    .into_any_element()
            }
            "Camera" => {
                let is_persp = json_bool(comp, "isPerspective", true);
                let fov = json_f32(comp, "fov", 45.0);
                let near = json_f32(comp, "near", 0.1);
                let far = json_f32(comp, "far", 1000.0);
                let ortho = json_f32(comp, "orthoSize", 10.0);
                let eng = self.engine.clone();
                div()
                    .flex()
                    .flex_col()
                    .gap_1p5()
                    .child(self.bool_row("Projection", if is_persp { "Perspective" } else { "Orthographic" }, "cam_proj", is_persp, cx, {
                        let eng = eng.clone();
                        move |next| {
                            eng.borrow().set_camera(uuid, next, fov, near, far, ortho);
                        }
                    }))
                    .child(self.float_row("FOV", "cam_fov", fov, 0.25, cx, {
                        let eng = eng.clone();
                        move |v| {
                            eng.borrow().set_camera(uuid, is_persp, v.clamp(10.0, 140.0), near, far, ortho);
                        }
                    }))
                    .child(self.float_row("Near", "cam_near", near, 0.01, cx, {
                        let eng = eng.clone();
                        move |v| {
                            eng.borrow().set_camera(uuid, is_persp, fov, v.max(0.001), far, ortho);
                        }
                    }))
                    .child(self.float_row("Far", "cam_far", far, 1.0, cx, {
                        let eng = eng.clone();
                        move |v| {
                            eng.borrow().set_camera(uuid, is_persp, fov, near, v.max(near + 1.0), ortho);
                        }
                    }))
                    .when(!is_persp, |this| {
                        this.child(self.float_row("Ortho Size", "cam_ortho", ortho, 0.1, cx, {
                            let eng = eng.clone();
                            move |v| {
                                eng.borrow().set_camera(uuid, is_persp, fov, near, far, v.max(0.1));
                            }
                        }))
                    })
                    .into_any_element()
            }
            "DirectionalLight" => {
                let color = json_vec4(comp, "color", [1.0, 1.0, 1.0, 1.0]);
                let intensity = json_f32(comp, "intensity", 1.0);
                let shadow_dist = json_f32(comp, "shadowDistance", 100.0);
                let cast = json_bool(comp, "castShadows", true);
                let eng = self.engine.clone();
                div()
                    .flex()
                    .flex_col()
                    .gap_1p5()
                    .child(self.vec4_scrub("Color", "dl_c", color, 0.01, cx, {
                        let eng = eng.clone();
                        move |c| {
                            eng.borrow().set_directional_light(uuid, c, intensity, shadow_dist, cast);
                        }
                    }))
                    .child(self.float_row("Intensity", "dl_i", intensity, 0.05, cx, {
                        let eng = eng.clone();
                        move |v| {
                            eng.borrow().set_directional_light(uuid, color, v.max(0.0), shadow_dist, cast);
                        }
                    }))
                    .child(self.float_row("Shadow Dist", "dl_s", shadow_dist, 0.5, cx, {
                        let eng = eng.clone();
                        move |v| {
                            eng.borrow().set_directional_light(uuid, color, intensity, v.max(1.0), cast);
                        }
                    }))
                    .child(self.bool_row("Cast Shadows", if cast { "On" } else { "Off" }, "dl_cast", cast, cx, {
                        let eng = eng.clone();
                        move |b| {
                            eng.borrow().set_directional_light(uuid, color, intensity, shadow_dist, b);
                        }
                    }))
                    .into_any_element()
            }
            "PointLight" => {
                let color = json_vec4(comp, "color", [1.0, 1.0, 1.0, 1.0]);
                let intensity = json_f32(comp, "intensity", 1.0);
                let range = json_f32(comp, "range", 10.0);
                let enabled = json_bool(comp, "enabled", true);
                let eng = self.engine.clone();
                div()
                    .flex()
                    .flex_col()
                    .gap_1p5()
                    .child(self.vec4_scrub("Color", "pl_c", color, 0.01, cx, {
                        let eng = eng.clone();
                        move |c| {
                            eng.borrow().set_point_light(uuid, c, intensity, range, enabled);
                        }
                    }))
                    .child(self.float_row("Intensity", "pl_i", intensity, 0.05, cx, {
                        let eng = eng.clone();
                        move |v| {
                            eng.borrow().set_point_light(uuid, color, v.max(0.0), range, enabled);
                        }
                    }))
                    .child(self.float_row("Range", "pl_r", range, 0.1, cx, {
                        let eng = eng.clone();
                        move |v| {
                            eng.borrow().set_point_light(uuid, color, intensity, v.max(0.1), enabled);
                        }
                    }))
                    .child(self.bool_row("Enabled", if enabled { "On" } else { "Off" }, "pl_en", enabled, cx, {
                        let eng = eng.clone();
                        move |b| {
                            eng.borrow().set_point_light(uuid, color, intensity, range, b);
                        }
                    }))
                    .into_any_element()
            }
            "SpotLight" => {
                let color = json_vec4(comp, "color", [1.0, 1.0, 1.0, 1.0]);
                let intensity = json_f32(comp, "intensity", 1.0);
                let range = json_f32(comp, "range", 10.0);
                let inner = json_f32(comp, "innerCone", 12.5);
                let outer = json_f32(comp, "outerCone", 17.5);
                let enabled = json_bool(comp, "enabled", true);
                let eng = self.engine.clone();
                div()
                    .flex()
                    .flex_col()
                    .gap_1p5()
                    .child(self.vec4_scrub("Color", "sl_c", color, 0.01, cx, {
                        let eng = eng.clone();
                        move |c| {
                            eng.borrow().set_spot_light(uuid, c, intensity, range, inner, outer, enabled);
                        }
                    }))
                    .child(self.float_row("Intensity", "sl_i", intensity, 0.05, cx, {
                        let eng = eng.clone();
                        move |v| {
                            eng.borrow().set_spot_light(uuid, color, v.max(0.0), range, inner, outer, enabled);
                        }
                    }))
                    .child(self.float_row("Range", "sl_r", range, 0.1, cx, {
                        let eng = eng.clone();
                        move |v| {
                            eng.borrow().set_spot_light(uuid, color, intensity, v.max(0.1), inner, outer, enabled);
                        }
                    }))
                    .child(self.float_row("Inner Cone", "sl_in", inner, 0.25, cx, {
                        let eng = eng.clone();
                        move |v| {
                            eng.borrow().set_spot_light(uuid, color, intensity, range, v.clamp(0.0, outer), outer, enabled);
                        }
                    }))
                    .child(self.float_row("Outer Cone", "sl_out", outer, 0.25, cx, {
                        let eng = eng.clone();
                        move |v| {
                            eng.borrow().set_spot_light(uuid, color, intensity, range, inner, v.max(inner), enabled);
                        }
                    }))
                    .child(self.bool_row("Enabled", if enabled { "On" } else { "Off" }, "sl_en", enabled, cx, {
                        let eng = eng.clone();
                        move |b| {
                            eng.borrow().set_spot_light(uuid, color, intensity, range, inner, outer, b);
                        }
                    }))
                    .into_any_element()
            }
            "PointLight2D" => {
                let color = json_vec4(comp, "color", [1.0, 1.0, 1.0, 1.0]);
                let radius = json_f32(comp, "radius", 5.0);
                let intensity = json_f32(comp, "intensity", 1.0);
                let enabled = json_bool(comp, "enabled", true);
                let eng = self.engine.clone();
                div()
                    .flex()
                    .flex_col()
                    .gap_1p5()
                    .child(self.vec4_scrub("Color", "pl2_c", color, 0.01, cx, {
                        let eng = eng.clone();
                        move |c| {
                            eng.borrow().set_point_light_2d(uuid, c, radius, intensity, enabled);
                        }
                    }))
                    .child(self.float_row("Radius", "pl2_r", radius, 0.1, cx, {
                        let eng = eng.clone();
                        move |v| {
                            eng.borrow().set_point_light_2d(uuid, color, v.max(0.1), intensity, enabled);
                        }
                    }))
                    .child(self.float_row("Intensity", "pl2_i", intensity, 0.05, cx, {
                        let eng = eng.clone();
                        move |v| {
                            eng.borrow().set_point_light_2d(uuid, color, radius, v.max(0.0), enabled);
                        }
                    }))
                    .child(self.bool_row("Enabled", if enabled { "On" } else { "Off" }, "pl2_en", enabled, cx, {
                        let eng = eng.clone();
                        move |b| {
                            eng.borrow().set_point_light_2d(uuid, color, radius, intensity, b);
                        }
                    }))
                    .into_any_element()
            }
            "Sprite2D" => {
                let color = json_vec4(comp, "color", [1.0, 1.0, 1.0, 1.0]);
                let tiling = json_vec2(comp, "tiling", [1.0, 1.0]);
                let flip_x = json_bool(comp, "flipX", false);
                let flip_y = json_bool(comp, "flipY", false);
                let eng = self.engine.clone();
                div()
                    .flex()
                    .flex_col()
                    .gap_1p5()
                    .child(self.vec4_scrub("Color", "sp_c", color, 0.01, cx, {
                        let eng = eng.clone();
                        move |c| {
                            eng.borrow().set_sprite_2d(uuid, c, tiling, flip_x, flip_y);
                        }
                    }))
                    .child(self.vec2_scrub("Tiling", "sp_t", tiling, 0.05, cx, {
                        let eng = eng.clone();
                        move |t| {
                            eng.borrow().set_sprite_2d(uuid, color, t, flip_x, flip_y);
                        }
                    }))
                    .child(self.bool_row("Flip X", if flip_x { "On" } else { "Off" }, "sp_fx", flip_x, cx, {
                        let eng = eng.clone();
                        move |b| {
                            eng.borrow().set_sprite_2d(uuid, color, tiling, b, flip_y);
                        }
                    }))
                    .child(self.bool_row("Flip Y", if flip_y { "On" } else { "Off" }, "sp_fy", flip_y, cx, {
                        let eng = eng.clone();
                        move |b| {
                            eng.borrow().set_sprite_2d(uuid, color, tiling, flip_x, b);
                        }
                    }))
                    .into_any_element()
            }
            "Circle2D" => {
                let color = json_vec4(comp, "color", [1.0, 1.0, 1.0, 1.0]);
                let thickness = json_f32(comp, "thickness", 1.0);
                let fade = json_f32(comp, "fade", 0.005);
                let eng = self.engine.clone();
                div()
                    .flex()
                    .flex_col()
                    .gap_1p5()
                    .child(self.vec4_scrub("Color", "ci_c", color, 0.01, cx, {
                        let eng = eng.clone();
                        move |c| {
                            eng.borrow().set_circle_2d(uuid, c, thickness, fade);
                        }
                    }))
                    .child(self.float_row("Thickness", "ci_th", thickness, 0.01, cx, {
                        let eng = eng.clone();
                        move |v| {
                            eng.borrow().set_circle_2d(uuid, color, v.clamp(0.0, 1.0), fade);
                        }
                    }))
                    .child(self.float_row("Fade", "ci_fd", fade, 0.005, cx, {
                        let eng = eng.clone();
                        move |v| {
                            eng.borrow().set_circle_2d(uuid, color, thickness, v.clamp(0.0, 1.0));
                        }
                    }))
                    .into_any_element()
            }
            "Rigidbody" => {
                let body_type = json_i32(comp, "bodyType", 0);
                let mass = json_f32(comp, "mass", 1.0);
                let lin_d = json_f32(comp, "linearDamping", 0.05);
                let ang_d = json_f32(comp, "angularDamping", 0.05);
                let fric = json_f32(comp, "friction", 0.5);
                let rest = json_f32(comp, "restitution", 0.0);
                let grav = json_bool(comp, "useGravity", true);
                let eng = self.engine.clone();
                let type_label = match body_type {
                    1 => "Kinematic",
                    2 => "Dynamic",
                    _ => "Static",
                };
                div()
                    .flex()
                    .flex_col()
                    .gap_1p5()
                    .child(self.cycle_row("Body Type", type_label, "rb_bt", cx, {
                        let eng = eng.clone();
                        move || {
                            let next = (body_type + 1) % 3;
                            eng.borrow().set_rigidbody(uuid, next, mass, lin_d, ang_d, fric, rest, grav);
                        }
                    }))
                    .child(self.float_row("Mass", "rb_m", mass, 0.1, cx, {
                        let eng = eng.clone();
                        move |v| {
                            eng.borrow().set_rigidbody(uuid, body_type, v.max(0.01), lin_d, ang_d, fric, rest, grav);
                        }
                    }))
                    .child(self.float_row("Friction", "rb_f", fric, 0.02, cx, {
                        let eng = eng.clone();
                        move |v| {
                            eng.borrow().set_rigidbody(uuid, body_type, mass, lin_d, ang_d, v.clamp(0.0, 1.0), rest, grav);
                        }
                    }))
                    .child(self.float_row("Restitution", "rb_r", rest, 0.02, cx, {
                        let eng = eng.clone();
                        move |v| {
                            eng.borrow().set_rigidbody(uuid, body_type, mass, lin_d, ang_d, fric, v.clamp(0.0, 1.0), grav);
                        }
                    }))
                    .child(self.bool_row("Use Gravity", if grav { "On" } else { "Off" }, "rb_g", grav, cx, {
                        let eng = eng.clone();
                        move |b| {
                            eng.borrow().set_rigidbody(uuid, body_type, mass, lin_d, ang_d, fric, rest, b);
                        }
                    }))
                    .into_any_element()
            }
            "Rigidbody2D" => {
                let body_type = json_i32(comp, "bodyType", 0);
                let grav_scale = json_f32(comp, "gravityScale", 1.0);
                let lin_d = json_f32(comp, "linearDamping", 0.0);
                let ang_d = json_f32(comp, "angularDamping", 0.0);
                let fixed_rot = json_bool(comp, "fixedRotation", false);
                let awake = json_bool(comp, "isAwake", true);
                let enabled = json_bool(comp, "isEnabled", true);
                let eng = self.engine.clone();
                let type_label = match body_type {
                    1 => "Kinematic",
                    2 => "Dynamic",
                    _ => "Static",
                };
                div()
                    .flex()
                    .flex_col()
                    .gap_1p5()
                    .child(self.cycle_row("Body Type", type_label, "rb2_bt", cx, {
                        let eng = eng.clone();
                        move || {
                            let next = (body_type + 1) % 3;
                            eng.borrow().set_rigidbody_2d(uuid, next, grav_scale, lin_d, ang_d, fixed_rot, awake, enabled);
                        }
                    }))
                    .child(self.float_row("Gravity Scale", "rb2_gs", grav_scale, 0.05, cx, {
                        let eng = eng.clone();
                        move |v| {
                            eng.borrow().set_rigidbody_2d(uuid, body_type, v, lin_d, ang_d, fixed_rot, awake, enabled);
                        }
                    }))
                    .child(self.bool_row("Fixed Rotation", if fixed_rot { "On" } else { "Off" }, "rb2_fr", fixed_rot, cx, {
                        let eng = eng.clone();
                        move |b| {
                            eng.borrow().set_rigidbody_2d(uuid, body_type, grav_scale, lin_d, ang_d, b, awake, enabled);
                        }
                    }))
                    .into_any_element()
            }
            "BoxCollider" => {
                let center = json_vec3(comp, "center", [0.0, 0.0, 0.0]);
                let size = json_vec3(comp, "size", [1.0, 1.0, 1.0]);
                let eng = self.engine.clone();
                div()
                    .flex()
                    .flex_col()
                    .gap_1p5()
                    .child(self.vec3_scrub("Center", "bc_c", center, 0.02, cx, {
                        let eng = eng.clone();
                        move |v| {
                            eng.borrow().set_box_collider(uuid, v, size);
                        }
                    }))
                    .child(self.vec3_scrub("Size", "bc_s", size, 0.02, cx, {
                        let eng = eng.clone();
                        move |v| {
                            eng.borrow().set_box_collider(uuid, center, v);
                        }
                    }))
                    .into_any_element()
            }
            "SphereCollider" => {
                let center = json_vec3(comp, "center", [0.0, 0.0, 0.0]);
                let radius = json_f32(comp, "radius", 0.5);
                let eng = self.engine.clone();
                div()
                    .flex()
                    .flex_col()
                    .gap_1p5()
                    .child(self.vec3_scrub("Center", "sc_c", center, 0.02, cx, {
                        let eng = eng.clone();
                        move |v| {
                            eng.borrow().set_sphere_collider(uuid, v, radius);
                        }
                    }))
                    .child(self.float_row("Radius", "sc_r", radius, 0.02, cx, {
                        let eng = eng.clone();
                        move |v| {
                            eng.borrow().set_sphere_collider(uuid, center, v.max(0.01));
                        }
                    }))
                    .into_any_element()
            }
            "CapsuleCollider" => {
                let center = json_vec3(comp, "center", [0.0, 0.0, 0.0]);
                let radius = json_f32(comp, "radius", 0.5);
                let height = json_f32(comp, "height", 1.0);
                let eng = self.engine.clone();
                div()
                    .flex()
                    .flex_col()
                    .gap_1p5()
                    .child(self.vec3_scrub("Center", "cc_c", center, 0.02, cx, {
                        let eng = eng.clone();
                        move |v| {
                            eng.borrow().set_capsule_collider(uuid, v, radius, height);
                        }
                    }))
                    .child(self.float_row("Radius", "cc_r", radius, 0.02, cx, {
                        let eng = eng.clone();
                        move |v| {
                            eng.borrow().set_capsule_collider(uuid, center, v.max(0.01), height);
                        }
                    }))
                    .child(self.float_row("Height", "cc_h", height, 0.02, cx, {
                        let eng = eng.clone();
                        move |v| {
                            eng.borrow().set_capsule_collider(uuid, center, radius, v.max(0.01));
                        }
                    }))
                    .into_any_element()
            }
            "BoxCollider2D" => {
                let offset = json_vec2(comp, "offset", [0.0, 0.0]);
                let size = json_vec2(comp, "size", [0.5, 0.5]);
                let density = json_f32(comp, "density", 1.0);
                let friction = json_f32(comp, "friction", 0.5);
                let restitution = json_f32(comp, "restitution", 0.0);
                let is_sensor = json_bool(comp, "isSensor", false);
                let eng = self.engine.clone();
                div()
                    .flex()
                    .flex_col()
                    .gap_1p5()
                    .child(self.vec2_scrub("Offset", "bc2_o", offset, 0.02, cx, {
                        let eng = eng.clone();
                        move |v| {
                            eng.borrow().set_box_collider_2d(uuid, v, size, density, friction, restitution, is_sensor);
                        }
                    }))
                    .child(self.vec2_scrub("Size", "bc2_s", size, 0.02, cx, {
                        let eng = eng.clone();
                        move |v| {
                            eng.borrow().set_box_collider_2d(uuid, offset, v, density, friction, restitution, is_sensor);
                        }
                    }))
                    .child(self.bool_row("Sensor", if is_sensor { "On" } else { "Off" }, "bc2_sen", is_sensor, cx, {
                        let eng = eng.clone();
                        move |b| {
                            eng.borrow().set_box_collider_2d(uuid, offset, size, density, friction, restitution, b);
                        }
                    }))
                    .into_any_element()
            }
            "CircleCollider2D" => {
                let center = json_vec2(comp, "center", [0.0, 0.0]);
                let radius = json_f32(comp, "radius", 0.5);
                let density = json_f32(comp, "density", 1.0);
                let friction = json_f32(comp, "friction", 0.5);
                let restitution = json_f32(comp, "restitution", 0.0);
                let is_sensor = json_bool(comp, "isSensor", false);
                let eng = self.engine.clone();
                div()
                    .flex()
                    .flex_col()
                    .gap_1p5()
                    .child(self.vec2_scrub("Center", "cc2_c", center, 0.02, cx, {
                        let eng = eng.clone();
                        move |v| {
                            eng.borrow().set_circle_collider_2d(uuid, v, radius, density, friction, restitution, is_sensor);
                        }
                    }))
                    .child(self.float_row("Radius", "cc2_r", radius, 0.02, cx, {
                        let eng = eng.clone();
                        move |v| {
                            eng.borrow().set_circle_collider_2d(uuid, center, v.max(0.01), density, friction, restitution, is_sensor);
                        }
                    }))
                    .into_any_element()
            }
            "CharacterController" => {
                let radius = json_f32(comp, "radius", 0.35);
                let height = json_f32(comp, "height", 1.8);
                let step = json_f32(comp, "maxStepHeight", 0.35);
                let slope = json_f32(comp, "maxSlopeAngle", 45.0);
                let mass = json_f32(comp, "mass", 70.0);
                let friction = json_f32(comp, "friction", 0.5);
                let eng = self.engine.clone();
                div()
                    .flex()
                    .flex_col()
                    .gap_1p5()
                    .child(self.float_row("Radius", "ch_r", radius, 0.01, cx, {
                        let eng = eng.clone();
                        move |v| {
                            eng.borrow().set_character_controller(uuid, v.max(0.05), height, step, slope, mass, friction);
                        }
                    }))
                    .child(self.float_row("Height", "ch_h", height, 0.02, cx, {
                        let eng = eng.clone();
                        move |v| {
                            eng.borrow().set_character_controller(uuid, radius, v.max(0.1), step, slope, mass, friction);
                        }
                    }))
                    .child(self.float_row("Mass", "ch_m", mass, 0.5, cx, {
                        let eng = eng.clone();
                        move |v| {
                            eng.borrow().set_character_controller(uuid, radius, height, step, slope, v.max(1.0), friction);
                        }
                    }))
                    .into_any_element()
            }
            "AudioSource" => {
                let volume = json_f32(comp, "volume", 1.0);
                let pitch = json_f32(comp, "pitch", 1.0);
                let pan = json_f32(comp, "pan", 0.0);
                let play_on_start = json_bool(comp, "playOnStart", false);
                let loop_audio = json_bool(comp, "loop", false);
                let eng = self.engine.clone();
                div()
                    .flex()
                    .flex_col()
                    .gap_1p5()
                    .child(self.float_row("Volume", "au_v", volume, 0.02, cx, {
                        let eng = eng.clone();
                        move |v| {
                            eng.borrow().set_audio_source(uuid, v.clamp(0.0, 4.0), pitch, pan, play_on_start, loop_audio);
                        }
                    }))
                    .child(self.float_row("Pitch", "au_p", pitch, 0.02, cx, {
                        let eng = eng.clone();
                        move |v| {
                            eng.borrow().set_audio_source(uuid, volume, v.clamp(0.1, 4.0), pan, play_on_start, loop_audio);
                        }
                    }))
                    .child(self.bool_row("Play On Start", if play_on_start { "On" } else { "Off" }, "au_pos", play_on_start, cx, {
                        let eng = eng.clone();
                        move |b| {
                            eng.borrow().set_audio_source(uuid, volume, pitch, pan, b, loop_audio);
                        }
                    }))
                    .child(self.bool_row("Loop", if loop_audio { "On" } else { "Off" }, "au_lp", loop_audio, cx, {
                        let eng = eng.clone();
                        move |b| {
                            eng.borrow().set_audio_source(uuid, volume, pitch, pan, play_on_start, b);
                        }
                    }))
                    .into_any_element()
            }
            "WorldEnvironment" => {
                let exposure = json_f32(comp, "exposure", 1.0);
                let gamma = json_f32(comp, "gamma", 2.2);
                let ambient = json_f32(comp, "ambient", 0.15);
                let fog_density = json_f32(comp, "fogDensity", 0.0);
                let fog_color = json_vec4(comp, "fogColor", [0.5, 0.6, 0.7, 1.0]);
                let fog_start = json_f32(comp, "fogStart", 10.0);
                let fog_end = json_f32(comp, "fogEnd", 100.0);
                let eng = self.engine.clone();
                div()
                    .flex()
                    .flex_col()
                    .gap_1p5()
                    .child(self.float_row("Exposure", "we_exp", exposure, 0.02, cx, {
                        let eng = eng.clone();
                        move |v| {
                            eng.borrow().set_world_environment(uuid, v.max(0.01), gamma, ambient, fog_density, fog_color, fog_start, fog_end);
                        }
                    }))
                    .child(self.float_row("Gamma", "we_gam", gamma, 0.02, cx, {
                        let eng = eng.clone();
                        move |v| {
                            eng.borrow().set_world_environment(uuid, exposure, v.max(0.1), ambient, fog_density, fog_color, fog_start, fog_end);
                        }
                    }))
                    .child(self.float_row("Ambient", "we_amb", ambient, 0.01, cx, {
                        let eng = eng.clone();
                        move |v| {
                            eng.borrow().set_world_environment(uuid, exposure, gamma, v.max(0.0), fog_density, fog_color, fog_start, fog_end);
                        }
                    }))
                    .child(self.float_row("Fog Density", "we_fg", fog_density, 0.005, cx, {
                        let eng = eng.clone();
                        move |v| {
                            eng.borrow().set_world_environment(uuid, exposure, gamma, ambient, v.max(0.0), fog_color, fog_start, fog_end);
                        }
                    }))
                    .into_any_element()
            }
            "LuaScript" => {
                let path = comp
                    .get("scriptPath")
                    .and_then(|v| v.as_str())
                    .unwrap_or("(none)");
                let mut rows = vec![kv_row("Script", path.to_string())];
                if let Some(fields) = comp.get("fields").and_then(|f| f.as_object()) {
                    for (k, v) in fields {
                        let val_str = v
                            .get("value")
                            .map(|val| val.to_string())
                            .unwrap_or_else(|| "null".to_string());
                        rows.push(kv_row(k.clone(), val_str));
                    }
                }
                div().flex().flex_col().gap_1().children(rows).into_any_element()
            }
            _ => {
                // Generic read-only JSON property fallback for Script, StaticMesh, SkeletalMesh, etc.
                let mut rows = Vec::new();
                if let Some(obj) = comp.as_object() {
                    for (k, v) in obj {
                        if k == "type" || k == "displayName" {
                            continue;
                        }
                        rows.push(kv_row(k.clone(), v.to_string()));
                    }
                }
                if rows.is_empty() {
                    div()
                        .text_size(font_xs())
                        .text_color(c(TEXT_MUTED))
                        .child("No editable properties.")
                        .into_any_element()
                } else {
                    div().flex().flex_col().gap_1().children(rows).into_any_element()
                }
            }
        }
    }

    fn vec2_scrub(
        &self,
        label: &'static str,
        id_prefix: &'static str,
        v: [f32; 2],
        step: f32,
        cx: &mut Context<Self>,
        apply: impl Fn([f32; 2]) + 'static,
    ) -> AnyElement {
        let apply = Rc::new(apply);
        let a0 = apply.clone();
        let a1 = apply;
        div()
            .flex()
            .flex_col()
            .gap_0p5()
            .child(div().text_size(font_xs()).text_color(c(TEXT_MUTED)).child(label))
            .child(
                div()
                    .flex()
                    .gap_1()
                    .child(self.scrub_chip(id_prefix, 0, "X", v[0], step, cx, move |nx| {
                        a0([nx, v[1]])
                    }))
                    .child(self.scrub_chip(id_prefix, 1, "Y", v[1], step, cx, move |ny| {
                        a1([v[0], ny])
                    })),
            )
            .into_any_element()
    }

    fn vec3_scrub(
        &self,
        label: &'static str,
        id_prefix: &'static str,
        v: [f32; 3],
        step: f32,
        cx: &mut Context<Self>,
        apply: impl Fn([f32; 3]) + 'static,
    ) -> AnyElement {
        let apply = Rc::new(apply);
        let a0 = apply.clone();
        let a1 = apply.clone();
        let a2 = apply;
        div()
            .flex()
            .flex_col()
            .gap_0p5()
            .child(div().text_size(font_xs()).text_color(c(TEXT_MUTED)).child(label))
            .child(
                div()
                    .flex()
                    .gap_1()
                    .child(self.scrub_chip(id_prefix, 0, "X", v[0], step, cx, move |nx| {
                        a0([nx, v[1], v[2]])
                    }))
                    .child(self.scrub_chip(id_prefix, 1, "Y", v[1], step, cx, move |ny| {
                        a1([v[0], ny, v[2]])
                    }))
                    .child(self.scrub_chip(id_prefix, 2, "Z", v[2], step, cx, move |nz| {
                        a2([v[0], v[1], nz])
                    })),
            )
            .into_any_element()
    }

    fn vec4_scrub(
        &self,
        label: &'static str,
        id_prefix: &'static str,
        v: [f32; 4],
        step: f32,
        cx: &mut Context<Self>,
        apply: impl Fn([f32; 4]) + 'static,
    ) -> AnyElement {
        let apply = Rc::new(apply);
        let a0 = apply.clone();
        let a1 = apply.clone();
        let a2 = apply.clone();
        let a3 = apply;
        div()
            .flex()
            .flex_col()
            .gap_0p5()
            .child(div().text_size(font_xs()).text_color(c(TEXT_MUTED)).child(label))
            .child(
                div()
                    .flex()
                    .gap_1()
                    .child(self.scrub_chip(id_prefix, 0, "R", v[0], step, cx, move |r| {
                        a0([r.clamp(0.0, 1.0), v[1], v[2], v[3]])
                    }))
                    .child(self.scrub_chip(id_prefix, 1, "G", v[1], step, cx, move |g| {
                        a1([v[0], g.clamp(0.0, 1.0), v[2], v[3]])
                    }))
                    .child(self.scrub_chip(id_prefix, 2, "B", v[2], step, cx, move |b| {
                        a2([v[0], v[1], b.clamp(0.0, 1.0), v[3]])
                    }))
                    .child(self.scrub_chip(id_prefix, 3, "A", v[3], step, cx, move |a| {
                        a3([v[0], v[1], v[2], a.clamp(0.0, 1.0)])
                    })),
            )
            .into_any_element()
    }

    fn float_row(
        &self,
        label: &'static str,
        id_prefix: &'static str,
        value: f32,
        step: f32,
        cx: &mut Context<Self>,
        apply: impl Fn(f32) + 'static,
    ) -> AnyElement {
        div()
            .flex()
            .items_center()
            .justify_between()
            .gap_2()
            .child(div().text_size(font_xs()).text_color(c(TEXT_MUTED)).child(label))
            .child(div().w(px(110.0)).child(self.scrub_chip(
                id_prefix,
                0,
                "",
                value,
                step,
                cx,
                apply,
            )))
            .into_any_element()
    }

    fn scrub_chip(
        &self,
        id_prefix: &'static str,
        axis_idx: usize,
        axis_label: &'static str,
        value: f32,
        step: f32,
        cx: &mut Context<Self>,
        apply: impl Fn(f32) + 'static,
    ) -> AnyElement {
        let apply = Rc::new(apply);
        div()
            .id((id_prefix, axis_idx))
            .flex_1()
            .h(px(20.0))
            .px_1p5()
            .bg(c(INPUT_BG))
            .border_1()
            .border_color(c(BORDER))
            .flex()
            .items_center()
            .justify_between()
            .text_size(font_xs())
            .cursor_ew_resize()
            .hover(|s| s.border_color(c(TEXT_MUTED)))
            .on_mouse_down(
                MouseButton::Left,
                cx.listener(move |this, ev: &MouseDownEvent, _, _| {
                    this.active_scrub = Some(ActiveScrub {
                        start_x: f32::from(ev.position.x),
                        start_val: value,
                        step,
                        apply: apply.clone(),
                    });
                }),
            )
            .when(!axis_label.is_empty(), |this| {
                this.child(div().text_color(c(TEXT_MUTED)).child(axis_label))
            })
            .child(
                div()
                    .text_color(c(TEXT))
                    .child(format!("{value:.2}")),
            )
            .into_any_element()
    }

    fn bool_row(
        &self,
        label: &'static str,
        state_text: &'static str,
        id: &'static str,
        current: bool,
        cx: &mut Context<Self>,
        apply: impl Fn(bool) + 'static,
    ) -> AnyElement {
        div()
            .flex()
            .items_center()
            .justify_between()
            .child(div().text_size(font_xs()).text_color(c(TEXT_MUTED)).child(label))
            .child(
                div()
                    .id(id)
                    .h(px(19.0))
                    .px_2()
                    .flex()
                    .items_center()
                    .text_size(font_xs())
                    .cursor_pointer()
                    .bg(c(if current { PRIMARY_BG } else { BTN_BG }))
                    .border_1()
                    .border_color(c(BORDER))
                    .text_color(c(if current { PRIMARY_FG } else { TEXT_SECONDARY }))
                    .on_click(cx.listener(move |_, _, _, cx| {
                        apply(!current);
                        cx.notify();
                    }))
                    .child(state_text),
            )
            .into_any_element()
    }

    fn cycle_row(
        &self,
        label: &'static str,
        current_text: &'static str,
        id: &'static str,
        cx: &mut Context<Self>,
        apply: impl Fn() + 'static,
    ) -> AnyElement {
        div()
            .flex()
            .items_center()
            .justify_between()
            .child(div().text_size(font_xs()).text_color(c(TEXT_MUTED)).child(label))
            .child(
                div()
                    .id(id)
                    .h(px(19.0))
                    .px_2()
                    .flex()
                    .items_center()
                    .text_size(font_xs())
                    .cursor_pointer()
                    .bg(c(BTN_BG))
                    .border_1()
                    .border_color(c(BORDER))
                    .text_color(c(TEXT_SECONDARY))
                    .hover(|s| s.bg(c(BTN_HOVER)).text_color(c(TEXT)))
                    .on_click(cx.listener(move |_, _, _, cx| {
                        apply();
                        cx.notify();
                    }))
                    .child(current_text),
            )
            .into_any_element()
    }
}

fn kv_row(key: impl Into<String>, val: impl Into<String>) -> AnyElement {
    let key: String = key.into();
    let val: String = val.into();
    div()
        .flex()
        .items_center()
        .justify_between()
        .gap_2()
        .text_size(font_xs())
        .child(div().text_color(c(TEXT_MUTED)).child(key))
        .child(
            div()
                .text_color(c(TEXT_SECONDARY))
                .truncate()
                .child(val),
        )
        .into_any_element()
}

fn json_f32(comp: &Value, key: &str, default: f32) -> f32 {
    comp.get(key)
        .and_then(|v| v.as_f64())
        .map(|f| f as f32)
        .unwrap_or(default)
}

fn json_i32(comp: &Value, key: &str, default: i32) -> i32 {
    comp.get(key)
        .and_then(|v| v.as_i64())
        .map(|i| i as i32)
        .unwrap_or(default)
}

fn json_bool(comp: &Value, key: &str, default: bool) -> bool {
    comp.get(key).and_then(|v| v.as_bool()).unwrap_or(default)
}

fn json_vec2(comp: &Value, key: &str, default: [f32; 2]) -> [f32; 2] {
    let Some(arr) = comp.get(key).and_then(|v| v.as_array()) else {
        return default;
    };
    if arr.len() < 2 {
        return default;
    }
    [
        arr[0].as_f64().unwrap_or(default[0] as f64) as f32,
        arr[1].as_f64().unwrap_or(default[1] as f64) as f32,
    ]
}

fn json_vec3(comp: &Value, key: &str, default: [f32; 3]) -> [f32; 3] {
    let Some(arr) = comp.get(key).and_then(|v| v.as_array()) else {
        return default;
    };
    if arr.len() < 3 {
        return default;
    }
    [
        arr[0].as_f64().unwrap_or(default[0] as f64) as f32,
        arr[1].as_f64().unwrap_or(default[1] as f64) as f32,
        arr[2].as_f64().unwrap_or(default[2] as f64) as f32,
    ]
}

fn json_vec4(comp: &Value, key: &str, default: [f32; 4]) -> [f32; 4] {
    let Some(arr) = comp.get(key).and_then(|v| v.as_array()) else {
        return default;
    };
    if arr.len() < 4 {
        return default;
    }
    [
        arr[0].as_f64().unwrap_or(default[0] as f64) as f32,
        arr[1].as_f64().unwrap_or(default[1] as f64) as f32,
        arr[2].as_f64().unwrap_or(default[2] as f64) as f32,
        arr[3].as_f64().unwrap_or(default[3] as f64) as f32,
    ]
}
