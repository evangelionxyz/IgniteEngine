#![allow(dead_code)]

//! Component-specific Inspector rendering and editing helpers.

use std::cell::RefCell;
use std::collections::HashMap;
use std::rc::Rc;

use gpui::{AnyElement, App, ElementId, Entity, ParentElement, Styled, Window, div, prelude::*, px};
use serde_json::Value;

use crate::engine::{EngineBridge, HierarchyNodeJson, comp_type_from_str};
use crate::ui::controls::{
    ButtonSize, ButtonVariant, color_swatch, segmented_pill, ui_badge, ui_button, ui_switch,
};
use crate::ui::icons::Icon;
use crate::ui::numeric_input::render_axis_tag;
use crate::ui::overlay::{
    EditorViewKind, OverlayState, notify_editor_views, notify_overlay_views, notify_scene_views,
};
use crate::ui::text_input::TextInput;
use crate::ui::theme::{
    AXIS_W, AXIS_X, AXIS_Y, AXIS_Z, BORDER, BTN_BG, RADIUS_SM, STATUS_INFO,
    STATUS_SUCCESS, SURFACE, TEXT, TEXT_MUTED, TEXT_SECONDARY, c, font_xs,
};

/// Shared map of persistent inline `TextInput` entities keyed by field ID.
pub type TextInputMap = Rc<RefCell<HashMap<String, (String, Entity<TextInput>)>>>;

/// Component type identifiers and labels supported by the Inspector.
pub const ALL_INSPECTABLE_COMPONENTS: &[(&str, &str, i32)] = &[
    ("Rendering", "Rendering", 2),
    ("Widget", "Widget UI", 6),
    ("StaticMesh", "Static Mesh", 12),
    ("SkeletalMesh", "Skeletal Mesh", 11),
    ("IrradianceVolume", "Irradiance Volume", 37),
    ("ReflectionProbe", "Reflection Probe", 38),
    ("Decal", "Decal", 45),
    ("VirtualCamera", "Virtual Camera", 46),
    ("SpringArm", "Spring Arm", 47),
    ("TimeDilation", "Time Dilation", 48),
    ("GameplayTag", "Gameplay Tag", 49),
    ("VfxEffect", "VFX Effect", 50),
    ("TrailRenderer", "Trail Renderer", 51),
    ("AudioReverbZone", "Audio Reverb Zone", 52),
    ("SaveableEntity", "Saveable Entity", 53),
    ("StreamingVolume", "Streaming Volume", 54),
    ("Animator2D", "Animator 2D", 26),
    ("PlaneCollider", "Plane Collider", 18),
    ("MeshCollider", "Mesh Collider", 22),
    ("HeightFieldCollider", "HeightField Collider", 31),
    ("PhysicsJoint", "Physics Joint", 34),
    ("Vehicle", "Vehicle", 40),
    ("Ragdoll", "Ragdoll", 41),
    ("AudioListener", "Audio Listener", 39),
    ("Script", "C# Script", 24),
    ("LuaScript", "Lua Script", 36),
    ("Terrain", "Terrain", 30),
    ("ParticleSystem", "Particle System", 33),
    ("NetworkIdentity", "Network Identity", 35),
    ("Prefab", "Prefab", 32),
    ("NavMesh", "NavMesh", 42),
    ("NavAgent", "NavAgent", 43),
    ("BehaviorTree", "Behavior Tree", 44),
    ("Arrow", "Arrow", 3),
    // Also ensure core/2D/physics/light types appear if added dynamically
    ("Camera", "Camera", 5),
    ("DirectionalLight", "Directional Light", 13),
    ("PointLight", "Point Light", 27),
    ("SpotLight", "Spot Light", 28),
    ("WorldEnvironment", "World Environment", 25),
    ("Sprite2D", "Sprite 2D", 7),
    ("Circle2D", "Circle 2D", 8),
    ("PointLight2D", "Point Light 2D", 9),
    ("Text", "Text", 10),
    ("Rigidbody", "Rigid Body", 17),
    ("BoxCollider", "Box Collider", 19),
    ("SphereCollider", "Sphere Collider", 20),
    ("CapsuleCollider", "Capsule Collider", 21),
    ("CharacterController", "Character Controller", 29),
    ("Rigidbody2D", "Rigid Body 2D", 16),
    ("BoxCollider2D", "Box Collider 2D", 14),
    ("CircleCollider2D", "Circle Collider 2D", 15),
    ("AudioSource", "Audio Source", 23),
];

/// Renders the extended component-specific fields for a scene entity.
// Builds the property fields for additional engine component types.
#[allow(clippy::too_many_arguments)]
pub fn render_extended_component_body(
    engine: &Rc<RefCell<EngineBridge>>,
    overlay: &Rc<RefCell<OverlayState>>,
    ext_cache: &Rc<RefCell<HashMap<(u64, i32), Value>>>,
    text_inputs: &TextInputMap,
    hierarchy: &[HierarchyNodeJson],
    uuid: u64,
    comp_type: &str,
    window: &Window,
    cx: &mut App,
) -> Option<AnyElement> {
    let cid = comp_type_from_str(comp_type)?;
    let j = {
        let cached = ext_cache.borrow().get(&(uuid, cid)).cloned();
        if let Some(v) = cached {
            v
        } else {
            let v = engine.borrow().component_get_json(uuid, cid);
            ext_cache.borrow_mut().insert((uuid, cid), v.clone());
            v
        }
    };
    if !j.is_object() {
        return None;
    }

    let set_field = {
        let eng = engine.clone();
        let cache = ext_cache.clone();
        move |payload: serde_json::Value, cx: &mut App| {
            eng.borrow().component_set_json(uuid, cid, &payload);
            cache.borrow_mut().remove(&(uuid, cid));
            notify_editor_views(EditorViewKind::Inspector, cx);
        }
    };

    let sw = |key: &'static str, label: &'static str| {
        let cur = j.get(key).and_then(|v| v.as_bool()).unwrap_or(false);
        let sf = set_field.clone();
        bool_row(
            format!("{uuid}-{cid}-{key}"),
            label,
            cur,
            move |next, cx| {
                sf(serde_json::json!({ key: next }), cx);
            },
        )
    };

    let flt = |key: &'static str, label: &'static str, step: f32, min_v: f32, max_v: f32| {
        let cur = j.get(key).and_then(|v| v.as_f64()).unwrap_or(0.0) as f32;
        let sf = set_field.clone();
        step_f32_row(
            format!("{uuid}-{cid}-{key}"),
            label,
            cur,
            step,
            min_v,
            max_v,
            move |next, cx| {
                sf(serde_json::json!({ key: next }), cx);
            },
        )
    };

    let int_r = |key: &'static str, label: &'static str, step: i64, min_v: i64, max_v: i64| {
        let cur = j.get(key).and_then(|v| v.as_i64()).unwrap_or(0);
        let sf = set_field.clone();
        step_i64_row(
            format!("{uuid}-{cid}-{key}"),
            label,
            cur,
            step,
            min_v,
            max_v,
            move |next, cx| {
                sf(serde_json::json!({ key: next }), cx);
            },
        )
    };

    let v3 = |key: &'static str, label: &'static str, step: f32| {
        let arr = extract_vec3(&j, key, [0.0, 0.0, 0.0]);
        let sf = set_field.clone();
        vec3_row(
            format!("{uuid}-{cid}-{key}"),
            label,
            arr,
            step,
            move |next, cx| {
                sf(serde_json::json!({ key: next }), cx);
            },
        )
    };

    let col = |key: &'static str, label: &'static str| {
        let rgba = extract_vec4(&j, key, [1.0, 1.0, 1.0, 1.0]);
        let eng = engine.clone();
        let cache = ext_cache.clone();
        let ov = overlay.clone();
        div()
            .h(px(22.0))
            .flex()
            .items_center()
            .justify_between()
            .text_size(font_xs())
            .child(div().text_color(c(TEXT_MUTED)).child(label))
            .child(color_swatch(
                ElementId::Name(format!("{uuid}-{cid}-col-{key}").into()),
                rgba,
                move |pos, _, cx| {
                    let eng_c = eng.clone();
                    let cache_c = cache.clone();
                    ov.borrow_mut().open_color_picker(
                        pos,
                        rgba,
                        true,
                        Rc::new(move |next_rgba, cx| {
                            eng_c.borrow().component_set_json(
                                uuid,
                                cid,
                                &serde_json::json!({ key: next_rgba }),
                            );
                            cache_c.borrow_mut().remove(&(uuid, cid));
                            notify_editor_views(EditorViewKind::Inspector, cx);
                        }),
                        cx,
                    );
                    notify_overlay_views(cx);
                },
            ))
            .into_any_element()
    };

    let info_kv = |k: &'static str, val: String| {
        div()
            .h(px(20.0))
            .flex()
            .items_center()
            .justify_between()
            .text_size(font_xs())
            .child(div().text_color(c(TEXT_MUTED)).child(k))
            .child(div().text_color(c(TEXT_SECONDARY)).truncate().child(val))
            .into_any_element()
    };

    let act_btn = |id: &'static str, lbl: &'static str, act: &'static str, ico: Icon| {
        let eng = engine.clone();
        let cache = ext_cache.clone();
        ui_button(
            ElementId::Name(format!("{uuid}-{cid}-{id}").into()),
            lbl,
            ButtonVariant::Secondary,
            ButtonSize::Xs,
            Some(ico),
        )
        .on_click(move |_, _, cx| {
            eng.borrow()
                .component_action(uuid, cid, act, &serde_json::json!({}));
            cache.borrow_mut().remove(&(uuid, cid));
            notify_editor_views(EditorViewKind::Inspector, cx);
        })
        .into_any_element()
    };

    let el = match comp_type {
        "Rendering" => {
            let mob = j.get("mobility").and_then(|v| v.as_i64()).unwrap_or(0) as usize;
            let eng = engine.clone();
            div()
                .flex()
                .flex_col()
                .gap_1()
                .child(sw("visible", "Visible"))
                .child(enum_row(
                    format!("{uuid}-mob"),
                    "Mobility",
                    &["Static", "Movable"],
                    mob,
                    move |idx, cx| {
                        eng.borrow().component_set_json(
                            uuid,
                            cid,
                            &serde_json::json!({ "mobility": idx }),
                        );
                        notify_editor_views(EditorViewKind::Inspector, cx);
                    },
                ))
                .child(sw("castShadow", "Cast Shadow"))
                .child(sw("receiveShadow", "Receive Shadow"))
                .child(sw("contributeGI", "Contribute GI"))
                .child(sw("receiveGI", "Receive GI"))
                .into_any_element()
        }
        "Arrow" => div()
            .flex()
            .flex_col()
            .gap_1()
            .child(col("color", "Arrow Color"))
            .child(flt("length", "Length", 0.1, 0.05, 1000.0))
            .child(flt("headSize", "Head Size", 0.05, 0.01, 100.0))
            .child(sw("editorOnly", "Editor Only"))
            .into_any_element(),
        "Widget" => {
            let h = j.get("widgetHandle").and_then(|v| v.as_u64()).unwrap_or(0);
            let eng = engine.clone();
            crate::ui::asset_slot::ui_asset_slot(
                format!("{uuid}-wgt-h"),
                "Widget Asset",
                h,
                &["Widget"],
                true,
                engine,
                overlay,
                move |new_h, cx| {
                    eng.borrow().component_set_json(
                        uuid,
                        cid,
                        &serde_json::json!({ "widgetHandle": new_h }),
                    );
                    notify_editor_views(EditorViewKind::Inspector, cx);
                },
            )
        }
        "Text" => {
            let font_h = j.get("fontHandle").and_then(|v| v.as_u64()).unwrap_or(0);
            let text_val = j
                .get("text")
                .and_then(|v| v.as_str())
                .unwrap_or("")
                .to_string();
            let sf_txt = set_field.clone();
            let eng = engine.clone();
            div()
                .flex()
                .flex_col()
                .gap_1()
                .child(text_row(
                    text_inputs,
                    format!("{uuid}-{cid}-text"),
                    "Text",
                    &text_val,
                    "Enter text...",
                    window,
                    cx,
                    move |next, cx| {
                        sf_txt(serde_json::json!({ "text": next }), cx);
                    },
                ))
                .child(crate::ui::asset_slot::ui_asset_slot(
                    format!("{uuid}-txt-font"),
                    "Font",
                    font_h,
                    &["Font"],
                    true,
                    engine,
                    overlay,
                    move |new_h, cx| {
                        eng.borrow().component_set_json(
                            uuid,
                            cid,
                            &serde_json::json!({ "fontHandle": new_h }),
                        );
                        notify_editor_views(EditorViewKind::Inspector, cx);
                    },
                ))
                .child(flt("fontSize", "Font Size", 0.5, 1.0, 256.0))
                .child(flt("kerning", "Kerning", 0.1, -20.0, 50.0))
                .child(flt("lineSpacing", "Line Spacing", 0.1, 0.2, 5.0))
                .child(col("color", "Color"))
                .child(sw("screenSpace", "Screen Space"))
                .child(sw("billboard", "Billboard"))
                .child(sw("centerAlign", "Center Align"))
                .into_any_element()
        }
        "StaticMesh" => {
            let mesh_h = j.get("handle").and_then(|v| v.as_u64()).unwrap_or(0);
            let overrides: Vec<u64> = j
                .get("materialOverrides")
                .and_then(|v| v.as_array())
                .map(|a| a.iter().filter_map(|x| x.as_u64()).collect())
                .unwrap_or_default();
            let eng_m = engine.clone();
            let mut body = div()
                .flex()
                .flex_col()
                .gap_1()
                .child(crate::ui::asset_slot::ui_asset_slot(
                    format!("{uuid}-sm-h"),
                    "Static Mesh",
                    mesh_h,
                    &["StaticMesh", "Mesh", "Model"],
                    true,
                    engine,
                    overlay,
                    move |new_h, cx| {
                        eng_m.borrow().component_set_json(
                            uuid,
                            cid,
                            &serde_json::json!({ "handle": new_h }),
                        );
                        notify_editor_views(EditorViewKind::Inspector, cx);
                    },
                ))
                .child(flt("lodBias", "LOD Bias", 0.5, -4.0, 8.0));
            for (idx, &ov_h) in overrides.iter().enumerate() {
                let ov_vec = overrides.clone();
                let eng_o = engine.clone();
                body = body.child(crate::ui::asset_slot::ui_asset_slot(
                    format!("{uuid}-sm-mat-{idx}"),
                    format!("Material {idx}"),
                    ov_h,
                    &["Material"],
                    true,
                    engine,
                    overlay,
                    move |new_h, cx| {
                        let mut next = ov_vec.clone();
                        if idx < next.len() {
                            next[idx] = new_h;
                            eng_o.borrow().component_set_json(
                                uuid,
                                cid,
                                &serde_json::json!({ "materialOverrides": next }),
                            );
                            notify_editor_views(EditorViewKind::Inspector, cx);
                        }
                    },
                ));
            }
            body.child(act_btn(
                "extract",
                "Extract Mesh Parts",
                "decompose",
                Icon::Layers,
            ))
            .into_any_element()
        }
        "SkeletalMesh" => {
            let mesh_h = j.get("handle").and_then(|v| v.as_u64()).unwrap_or(0);
            let anim_h = j
                .get("animatorHandle")
                .and_then(|v| v.as_u64())
                .unwrap_or(0);
            let overrides: Vec<u64> = j
                .get("materialOverrides")
                .and_then(|v| v.as_array())
                .map(|a| a.iter().filter_map(|x| x.as_u64()).collect())
                .unwrap_or_default();
            let eng_m = engine.clone();
            let eng_a = engine.clone();
            let mut body = div()
                .flex()
                .flex_col()
                .gap_1()
                .child(crate::ui::asset_slot::ui_asset_slot(
                    format!("{uuid}-skm-h"),
                    "Skeletal Mesh",
                    mesh_h,
                    &["SkeletalMesh", "Model"],
                    true,
                    engine,
                    overlay,
                    move |new_h, cx| {
                        eng_m.borrow().component_set_json(
                            uuid,
                            cid,
                            &serde_json::json!({ "handle": new_h }),
                        );
                        notify_editor_views(EditorViewKind::Inspector, cx);
                    },
                ))
                .child(crate::ui::asset_slot::ui_asset_slot(
                    format!("{uuid}-skm-anim"),
                    "Animator",
                    anim_h,
                    &["AnimatorController", "LocomotionController"],
                    true,
                    engine,
                    overlay,
                    move |new_h, cx| {
                        eng_a.borrow().component_set_json(
                            uuid,
                            cid,
                            &serde_json::json!({ "animatorHandle": new_h }),
                        );
                        notify_editor_views(EditorViewKind::Inspector, cx);
                    },
                ));
            for (idx, &ov_h) in overrides.iter().enumerate() {
                let ov_vec = overrides.clone();
                let eng_o = engine.clone();
                body = body.child(crate::ui::asset_slot::ui_asset_slot(
                    format!("{uuid}-skm-mat-{idx}"),
                    format!("Material {idx}"),
                    ov_h,
                    &["Material"],
                    true,
                    engine,
                    overlay,
                    move |new_h, cx| {
                        let mut next = ov_vec.clone();
                        if idx < next.len() {
                            next[idx] = new_h;
                            eng_o.borrow().component_set_json(
                                uuid,
                                cid,
                                &serde_json::json!({ "materialOverrides": next }),
                            );
                            notify_editor_views(EditorViewKind::Inspector, cx);
                        }
                    },
                ));
            }
            body.child(sw("uniqueAnimator", "Unique Animator"))
                .child(sw("usePhysicsRootMotion", "Physics Root Motion"))
                .child(act_btn(
                    "extract",
                    "Extract Mesh Parts",
                    "decompose",
                    Icon::Layers,
                ))
                .into_any_element()
        }
        "IrradianceVolume" => {
            let mode = j.get("runtimeMode").and_then(|v| v.as_i64()).unwrap_or(2) as usize;
            let eng = engine.clone();
            div()
                .flex()
                .flex_col()
                .gap_1()
                .child(v3("extents", "Extents", 0.5))
                .child(flt("spacing", "Probe Spacing", 0.25, 0.25, 20.0))
                .child(int_r("bounces", "Bounces", 1, 1, 8))
                .child(enum_row(
                    format!("{uuid}-gi-mode"),
                    "Runtime Mode",
                    &["Off", "Fast", "LeakRes"],
                    mode,
                    move |idx, cx| {
                        eng.borrow().component_set_json(
                            uuid,
                            cid,
                            &serde_json::json!({ "runtimeMode": idx }),
                        );
                        notify_editor_views(EditorViewKind::Inspector, cx);
                    },
                ))
                .child(flt("intensity", "Intensity", 0.1, 0.0, 10.0))
                .child(flt("normalBias", "Normal Bias", 0.05, 0.0, 2.0))
                .child(sw("skyVisibilitySplit", "Sky Visibility Split"))
                .child(sw("dynamicRelight", "Dynamic Relight"))
                .child(act_btn("bake-gi", "Bake GI Volume", "bake_gi", Icon::Sun))
                .into_any_element()
        }
        "ReflectionProbe" => div()
            .flex()
            .flex_col()
            .gap_1()
            .child(v3("influenceExtents", "Influence Extents", 0.5))
            .child(v3("projectionExtents", "Projection Extents", 0.5))
            .child(flt("blendDistance", "Blend Distance", 0.25, 0.0, 20.0))
            .child(int_r("resolution", "Resolution", 64, 32, 1024))
            .child(flt("intensity", "Intensity", 0.1, 0.0, 10.0))
            .child(sw("boxProjection", "Box Projection"))
            .child(sw("normalize", "Normalize"))
            .child(act_btn(
                "bake-rp",
                "Bake Probes",
                "bake_probes",
                Icon::Sparkles,
            ))
            .into_any_element(),
        "Decal" => {
            let alb_h = j.get("albedoTexture").and_then(|v| v.as_u64()).unwrap_or(0);
            let nrm_h = j.get("normalTexture").and_then(|v| v.as_u64()).unwrap_or(0);
            let rgh_h = j
                .get("roughnessTexture")
                .and_then(|v| v.as_u64())
                .unwrap_or(0);
            let tex_slot = |sfx: &'static str, lbl: &'static str, key: &'static str, cur: u64| {
                let eng = engine.clone();
                crate::ui::asset_slot::ui_asset_slot(
                    format!("{uuid}-decal-{sfx}"),
                    lbl,
                    cur,
                    &["Texture"],
                    true,
                    engine,
                    overlay,
                    move |new_h, cx| {
                        eng.borrow().component_set_json(
                            uuid,
                            cid,
                            &serde_json::json!({ key: new_h }),
                        );
                        notify_editor_views(EditorViewKind::Inspector, cx);
                    },
                )
            };
            div()
                .flex()
                .flex_col()
                .gap_1()
                .child(sw("visible", "Visible"))
                .child(col("tint", "Tint Color"))
                .child(tex_slot("alb", "Albedo Map", "albedoTexture", alb_h))
                .child(tex_slot("nrm", "Normal Map", "normalTexture", nrm_h))
                .child(tex_slot("rgh", "Roughness Map", "roughnessTexture", rgh_h))
                .child(v3("boxExtents", "Box Extents", 0.25))
                .child(flt("opacity", "Opacity", 0.1, 0.0, 1.0))
                .child(flt(
                    "roughnessOverride",
                    "Roughness Override",
                    0.1,
                    -1.0,
                    1.0,
                ))
                .child(flt("metallicOverride", "Metallic Override", 0.1, -1.0, 1.0))
                .child(flt("angleFadeThreshold", "Angle Fade", 0.05, 0.0, 1.0))
                .child(int_r("sortPriority", "Sort Priority", 1, -100, 100))
                .child(flt("lifetime", "Lifetime (0=inf)", 0.5, 0.0, 600.0))
                .child(flt("fadeOutDuration", "Fade Out (s)", 0.1, 0.0, 30.0))
                .into_any_element()
        }
        "Animator2D" => {
            let ctrl_h = j
                .get("controllerHandle")
                .and_then(|v| v.as_u64())
                .unwrap_or(0);
            let eng = engine.clone();
            div()
                .flex()
                .flex_col()
                .gap_1()
                .child(crate::ui::asset_slot::ui_asset_slot(
                    format!("{uuid}-a2d-ctrl"),
                    "Controller",
                    ctrl_h,
                    &["AnimatorController2D"],
                    true,
                    engine,
                    overlay,
                    move |new_h, cx| {
                        eng.borrow().component_set_json(
                            uuid,
                            cid,
                            &serde_json::json!({ "controllerHandle": new_h }),
                        );
                        notify_editor_views(EditorViewKind::Inspector, cx);
                    },
                ))
                .child(info_kv(
                    "Current State",
                    j.get("currentState")
                        .and_then(|v| v.as_str())
                        .unwrap_or("(none)")
                        .to_string(),
                ))
                .into_any_element()
        }
        "PlaneCollider" => div()
            .flex()
            .flex_col()
            .gap_1()
            .child(v3("center", "Center", 0.1))
            .child(v3("scale", "Scale", 0.25))
            .into_any_element(),
        "MeshCollider" => div()
            .flex()
            .flex_col()
            .gap_1()
            .child(v3("center", "Center", 0.1))
            .child(sw("convex", "Convex Hull"))
            .child(info_kv(
                "Geometry",
                format!(
                    "{} verts / {} idx",
                    j.get("vertexCount").and_then(|v| v.as_u64()).unwrap_or(0),
                    j.get("indexCount").and_then(|v| v.as_u64()).unwrap_or(0)
                ),
            ))
            .into_any_element(),
        "HeightFieldCollider" => div()
            .flex()
            .flex_col()
            .gap_1()
            .child(v3("center", "Center", 0.1))
            .child(v3("scale", "Scale", 0.5))
            .child(info_kv(
                "Samples",
                format!(
                    "{}",
                    j.get("sampleCount").and_then(|v| v.as_u64()).unwrap_or(0)
                ),
            ))
            .into_any_element(),
        "PhysicsJoint" => {
            let jt = j.get("type").and_then(|v| v.as_i64()).unwrap_or(0) as usize;
            let connected = j
                .get("connectedEntity")
                .and_then(|v| v.as_u64())
                .unwrap_or(0);
            let sf_ent = set_field.clone();
            let joint_labels = [
                "Fixed",
                "Distance",
                "Point",
                "Hinge",
                "Slider",
                "Cone",
                "SwingTwist",
                "SixDOF",
            ];
            let joint_idx = jt.min(joint_labels.len() - 1);
            let eng_prev = engine.clone();
            let eng_next = engine.clone();
            div()
                .flex()
                .flex_col()
                .gap_1()
                .child(sw("enabled", "Enabled"))
                .child(entity_picker_row(
                    format!("{uuid}-joint-ent"),
                    "Connected",
                    connected,
                    Some(uuid),
                    hierarchy,
                    move |next_id, cx| {
                        sf_ent(serde_json::json!({ "connectedEntity": next_id }), cx);
                    },
                ))
                .child(
                    div()
                        .h(px(22.0))
                        .flex()
                        .items_center()
                        .justify_between()
                        .gap_1()
                        .text_size(font_xs())
                        .child(div().text_color(c(TEXT_MUTED)).child("Type"))
                        .child(
                            div()
                                .flex()
                                .items_center()
                                .gap_1()
                                .child(
                                    ui_button(
                                        ElementId::Name(format!("{uuid}-jt-prev").into()),
                                        "<",
                                        ButtonVariant::Secondary,
                                        ButtonSize::Xs,
                                        None,
                                    )
                                    .on_click(move |_, _, cx| {
                                        let next = (joint_idx + joint_labels.len() - 1)
                                            % joint_labels.len();
                                        eng_prev.borrow().component_set_json(
                                            uuid,
                                            cid,
                                            &serde_json::json!({ "type": next }),
                                        );
                                        notify_editor_views(EditorViewKind::Inspector, cx);
                                    }),
                                )
                                .child(
                                    div()
                                        .min_w(px(68.0))
                                        .text_center()
                                        .text_color(c(TEXT))
                                        .child(joint_labels[joint_idx]),
                                )
                                .child(
                                    ui_button(
                                        ElementId::Name(format!("{uuid}-jt-next").into()),
                                        ">",
                                        ButtonVariant::Secondary,
                                        ButtonSize::Xs,
                                        None,
                                    )
                                    .on_click(move |_, _, cx| {
                                        let next = (joint_idx + 1) % joint_labels.len();
                                        eng_next.borrow().component_set_json(
                                            uuid,
                                            cid,
                                            &serde_json::json!({ "type": next }),
                                        );
                                        notify_editor_views(EditorViewKind::Inspector, cx);
                                    }),
                                ),
                        ),
                )
                .child(sw("autoConfigureConnected", "Auto-Configure Anchor"))
                .child(v3("localAnchorA", "Anchor A", 0.1))
                .child(v3("localAnchorB", "Anchor B", 0.1))
                .child(flt("breakForce", "Break Force", 50.0, 0.0, 100000.0))
                .child(flt("breakTorque", "Break Torque", 50.0, 0.0, 100000.0))
                .child(sw("enableLimits", "Enable Limits"))
                .child(flt("limitsMin", "Limits Min", 5.0, -180.0, 180.0))
                .child(flt("limitsMax", "Limits Max", 5.0, -180.0, 180.0))
                .child(sw("enableSpring", "Enable Spring"))
                .child(flt("springFrequency", "Spring Freq", 0.5, 0.1, 30.0))
                .child(flt("springDamping", "Spring Damping", 0.05, 0.0, 10.0))
                .into_any_element()
        }
        "Vehicle" => {
            let wheels: Vec<Value> = j
                .get("wheels")
                .and_then(|v| v.as_array())
                .cloned()
                .unwrap_or_default();
            let mut body = div()
                .flex()
                .flex_col()
                .gap_1()
                .child(sw("enabled", "Vehicle Enabled"))
                .child(info_kv(
                    "Telemetry",
                    format!(
                        "{:.1} km/h | {:.0} RPM | Gear {}",
                        j.get("speedKmh").and_then(|v| v.as_f64()).unwrap_or(0.0),
                        j.get("rpm").and_then(|v| v.as_f64()).unwrap_or(0.0),
                        j.get("gear").and_then(|v| v.as_i64()).unwrap_or(0),
                    ),
                ))
                .child(flt("maxEngineTorque", "Max Torque", 25.0, 0.0, 5000.0))
                .child(flt("minRPM", "Min RPM", 100.0, 100.0, 5000.0))
                .child(flt("maxRPM", "Max RPM", 250.0, 500.0, 20000.0))
                .child(flt("differentialRatio", "Diff Ratio", 0.1, 0.5, 10.0))
                .child(flt("maxPitchRollAngle", "Max Tilt (deg)", 2.0, 5.0, 89.0))
                .child(
                    div()
                        .flex()
                        .items_center()
                        .gap_1()
                        .child(act_btn(
                            "veh-add-w",
                            "+ Wheel",
                            "add_wheel",
                            Icon::Plus,
                        ))
                        .child(act_btn(
                            "veh-rm-w",
                            "- Wheel",
                            "remove_wheel",
                            Icon::Minus,
                        ))
                        .child(act_btn(
                            "veh-rst-w",
                            "Reset 4W",
                            "reset_default_wheels",
                            Icon::RefreshCw,
                        )),
                );
            for (wi, w) in wheels.iter().enumerate() {
                let w_radius = w.get("radius").and_then(|v| v.as_f64()).unwrap_or(0.35) as f32;
                let w_steer = w
                    .get("maxSteerAngle")
                    .and_then(|v| v.as_f64())
                    .unwrap_or(0.0) as f32;
                let w_susp = w
                    .get("suspensionMaxLength")
                    .and_then(|v| v.as_f64())
                    .unwrap_or(0.55) as f32;
                let w_driven = w.get("driven").and_then(|v| v.as_bool()).unwrap_or(true);
                let wheels_r = wheels.clone();
                let wheels_s = wheels.clone();
                let wheels_l = wheels.clone();
                let wheels_d = wheels.clone();
                let sf_r = set_field.clone();
                let sf_s = set_field.clone();
                let sf_l = set_field.clone();
                let sf_d = set_field.clone();
                body = body.child(
                    div()
                        .p_1p5()
                        .rounded(px(RADIUS_SM))
                        .bg(c(SURFACE))
                        .border_1()
                        .border_color(c(BORDER))
                        .flex()
                        .flex_col()
                        .gap_0p5()
                        .child(
                            div()
                                .text_size(font_xs())
                                .text_color(c(TEXT_SECONDARY))
                                .child(format!("Wheel {wi}")),
                        )
                        .child(step_f32_row(
                            format!("{uuid}-wh-{wi}-rad"),
                            "Radius",
                            w_radius,
                            0.02,
                            0.05,
                            3.0,
                            move |next, cx| {
                                let mut arr = wheels_r.clone();
                                if let Some(obj) = arr.get_mut(wi).and_then(|v| v.as_object_mut()) {
                                    obj.insert("radius".to_string(), serde_json::json!(next));
                                }
                                sf_r(serde_json::json!({ "wheels": arr }), cx);
                            },
                        ))
                        .child(step_f32_row(
                            format!("{uuid}-wh-{wi}-steer"),
                            "Max Steer",
                            w_steer,
                            1.0,
                            0.0,
                            75.0,
                            move |next, cx| {
                                let mut arr = wheels_s.clone();
                                if let Some(obj) = arr.get_mut(wi).and_then(|v| v.as_object_mut()) {
                                    obj.insert(
                                        "maxSteerAngle".to_string(),
                                        serde_json::json!(next),
                                    );
                                }
                                sf_s(serde_json::json!({ "wheels": arr }), cx);
                            },
                        ))
                        .child(step_f32_row(
                            format!("{uuid}-wh-{wi}-susp"),
                            "Susp Max",
                            w_susp,
                            0.05,
                            0.05,
                            3.0,
                            move |next, cx| {
                                let mut arr = wheels_l.clone();
                                if let Some(obj) = arr.get_mut(wi).and_then(|v| v.as_object_mut()) {
                                    obj.insert(
                                        "suspensionMaxLength".to_string(),
                                        serde_json::json!(next),
                                    );
                                }
                                sf_l(serde_json::json!({ "wheels": arr }), cx);
                            },
                        ))
                        .child(bool_row(
                            format!("{uuid}-wh-{wi}-drv"),
                            "Driven",
                            w_driven,
                            move |next, cx| {
                                let mut arr = wheels_d.clone();
                                if let Some(obj) = arr.get_mut(wi).and_then(|v| v.as_object_mut()) {
                                    obj.insert("driven".to_string(), serde_json::json!(next));
                                }
                                sf_d(serde_json::json!({ "wheels": arr }), cx);
                            },
                        )),
                );
            }
            body.into_any_element()
        }
        "Ragdoll" => {
            let bones: Vec<Value> = j
                .get("boneConfigs")
                .and_then(|v| v.as_array())
                .cloned()
                .unwrap_or_default();
            let mut body = div()
                .flex()
                .flex_col()
                .gap_1()
                .child(sw("active", "Ragdoll Active"))
                .child(flt("totalMass", "Total Mass", 5.0, 1.0, 500.0))
                .child(flt("blendWeight", "Blend Weight", 0.1, 0.0, 1.0))
                .child(int_r("physicsLayer", "Physics Layer", 1, 0, 31))
                .child(
                    div()
                        .flex()
                        .items_center()
                        .gap_1()
                        .child(act_btn(
                            "rag-auto",
                            "Auto-Generate Bones",
                            "auto_generate_bones",
                            Icon::Sparkles,
                        ))
                        .child(act_btn(
                            "rag-clr",
                            "Clear",
                            "clear_bones",
                            Icon::Trash2,
                        )),
                )
                .child(info_kv(
                    "Configured Bones",
                    format!("{}", bones.len()),
                ));
            for (bi, b) in bones.iter().enumerate() {
                let jname = b
                    .get("jointName")
                    .and_then(|v| v.as_str())
                    .unwrap_or("Bone")
                    .to_string();
                let use_cap = b.get("useCapsule").and_then(|v| v.as_bool()).unwrap_or(false);
                let b_mass = b.get("mass").and_then(|v| v.as_f64()).unwrap_or(5.0) as f32;
                let b_swing = b
                    .get("swingConeDeg")
                    .and_then(|v| v.as_f64())
                    .unwrap_or(45.0) as f32;
                let bones_c = bones.clone();
                let bones_m = bones.clone();
                let bones_s = bones.clone();
                let sf_c = set_field.clone();
                let sf_m = set_field.clone();
                let sf_s = set_field.clone();
                body = body.child(
                    div()
                        .p_1p5()
                        .rounded(px(RADIUS_SM))
                        .bg(c(SURFACE))
                        .border_1()
                        .border_color(c(BORDER))
                        .flex()
                        .flex_col()
                        .gap_0p5()
                        .child(
                            div()
                                .text_size(font_xs())
                                .text_color(c(TEXT_SECONDARY))
                                .truncate()
                                .child(jname),
                        )
                        .child(bool_row(
                            format!("{uuid}-rag-{bi}-cap"),
                            "Use Capsule",
                            use_cap,
                            move |next, cx| {
                                let mut arr = bones_c.clone();
                                if let Some(obj) = arr.get_mut(bi).and_then(|v| v.as_object_mut()) {
                                    obj.insert("useCapsule".to_string(), serde_json::json!(next));
                                }
                                sf_c(serde_json::json!({ "boneConfigs": arr }), cx);
                            },
                        ))
                        .child(step_f32_row(
                            format!("{uuid}-rag-{bi}-mass"),
                            "Mass",
                            b_mass,
                            0.5,
                            0.1,
                            200.0,
                            move |next, cx| {
                                let mut arr = bones_m.clone();
                                if let Some(obj) = arr.get_mut(bi).and_then(|v| v.as_object_mut()) {
                                    obj.insert("mass".to_string(), serde_json::json!(next));
                                }
                                sf_m(serde_json::json!({ "boneConfigs": arr }), cx);
                            },
                        ))
                        .child(step_f32_row(
                            format!("{uuid}-rag-{bi}-swing"),
                            "Swing Cone",
                            b_swing,
                            5.0,
                            0.0,
                            180.0,
                            move |next, cx| {
                                let mut arr = bones_s.clone();
                                if let Some(obj) = arr.get_mut(bi).and_then(|v| v.as_object_mut()) {
                                    obj.insert(
                                        "swingConeDeg".to_string(),
                                        serde_json::json!(next),
                                    );
                                }
                                sf_s(serde_json::json!({ "boneConfigs": arr }), cx);
                            },
                        )),
                );
            }
            body.into_any_element()
        }
        "AudioListener" => div()
            .flex()
            .flex_col()
            .gap_1()
            .child(sw("enabled", "Enabled"))
            .child(sw("primary", "Primary Listener"))
            .child(flt("dopplerScale", "Doppler Scale", 0.1, 0.0, 5.0))
            .child(flt("distanceFactor", "Distance Factor", 0.1, 0.01, 10.0))
            .child(flt("rolloffScale", "Rolloff Scale", 0.1, 0.0, 5.0))
            .into_any_element(),
        "Script" => {
            let cur_handle = j.get("scriptHandle").and_then(|v| v.as_u64()).unwrap_or(0);
            let cur_cls = j
                .get("className")
                .and_then(|v| v.as_str())
                .unwrap_or("EMPTY")
                .to_string();
            let available: Vec<(u64, String, String)> = j
                .get("availableScripts")
                .and_then(|v| v.as_array())
                .map(|arr| {
                    arr.iter()
                        .filter_map(|item| {
                            let cls = item.get("className")?.as_str()?.to_string();
                            let h = item.get("handle").and_then(|v| v.as_u64()).unwrap_or(0);
                            let path = item
                                .get("path")
                                .and_then(|v| v.as_str())
                                .unwrap_or("")
                                .to_string();
                            Some((h, cls, path))
                        })
                        .collect()
                })
                .unwrap_or_default();

            let sf_slot = set_field.clone();
            let sf_dd = set_field.clone();
            let dd_key = format!("{uuid}-{cid}-cs-class-dd");
            let dd_bounds = crate::ui::popover::new_trigger_bounds_map();
            let dd_overlay = overlay.clone();
            let active_label = if cur_cls.is_empty() || cur_cls == "EMPTY" {
                "(Select C# Script)".to_string()
            } else {
                cur_cls.clone()
            };
            let cur_cls_for_dd = cur_cls.clone();

            let mut body = div()
                .flex()
                .flex_col()
                .gap_1()
                .child(crate::ui::asset_slot::ui_asset_slot(
                    format!("{uuid}-{cid}-cs-asset"),
                    "C# Script",
                    cur_handle,
                    &["CSharpScript"],
                    true,
                    engine,
                    overlay,
                    move |new_h, cx| {
                        sf_slot(serde_json::json!({ "scriptHandle": new_h }), cx);
                        notify_editor_views(EditorViewKind::Inspector, cx);
                    },
                ))
                .child(crate::ui::property_row::property_row(
                    "Script Class",
                    crate::ui::popover::ui_combo_box(
                        format!("{dd_key}-btn"),
                        active_label,
                        Some(Icon::Code),
                        false,
                        Some(160.0),
                        dd_key.clone(),
                        dd_bounds.clone(),
                    )
                    .on_click(move |ev: &gpui::ClickEvent, _, cx| {
                        let bounds = crate::ui::popover::get_trigger_bounds(
                            &dd_bounds,
                            &dd_key,
                            ev.position(),
                        );
                        let mut items: Vec<crate::ui::context_menu::MenuItem> = Vec::new();
                        let sf_clear = sf_dd.clone();
                        items.push(crate::ui::context_menu::MenuItem::toggle(
                            "(None)",
                            cur_handle == 0 && (cur_cls_for_dd.is_empty() || cur_cls_for_dd == "EMPTY"),
                            move |_, cx| {
                                sf_clear(
                                    serde_json::json!({ "scriptHandle": 0, "className": "EMPTY" }),
                                    cx,
                                );
                                notify_editor_views(EditorViewKind::Inspector, cx);
                            },
                        ));
                        for (h, cls, path) in &available {
                            let h = *h;
                            let cls_c = cls.clone();
                            let sf_pick = sf_dd.clone();
                            let display = if !path.is_empty() {
                                let file = std::path::Path::new(path)
                                    .file_name()
                                    .and_then(|s| s.to_str())
                                    .unwrap_or(path);
                                format!("{cls}  ({file})")
                            } else {
                                cls.clone()
                            };
                            let selected = (cur_handle != 0 && cur_handle == h)
                                || (cur_handle == 0 && cur_cls_for_dd == *cls);
                            items.push(crate::ui::context_menu::MenuItem::toggle(
                                display,
                                selected,
                                move |_, cx| {
                                    sf_pick(
                                        serde_json::json!({
                                            "scriptHandle": h,
                                            "className": cls_c
                                        }),
                                        cx,
                                    );
                                    notify_editor_views(EditorViewKind::Inspector, cx);
                                },
                            ));
                        }
                        dd_overlay.borrow_mut().open_anchored_menu(
                            bounds,
                            crate::ui::popover::PopoverPlacement::BottomStart,
                            items,
                        );
                        notify_overlay_views(cx);
                    }),
                ));
            if cur_cls != "EMPTY" && !cur_cls.is_empty() {
                body = body.child(info_kv("Resolved Class", cur_cls.clone()));
            }
            let defs = j
                .get("fieldDefs")
                .and_then(|v| v.as_array())
                .cloned()
                .unwrap_or_default();
            let vals = j
                .get("fields")
                .and_then(|v| v.as_object())
                .cloned()
                .unwrap_or_default();
            let field_count = if !defs.is_empty() {
                defs.len()
            } else {
                vals.len()
            };
            body = body.child(
                div()
                    .mt_1()
                    .flex()
                    .items_center()
                    .justify_between()
                    .text_size(font_xs())
                    .child(
                        div()
                            .font_weight(gpui::FontWeight::SEMIBOLD)
                            .text_color(c(TEXT_SECONDARY))
                            .child(format!("Exposed Fields ({field_count})")),
                    )
                    .child(
                        ui_button(
                            ElementId::Name(format!("{uuid}-cs-refresh").into()),
                            "Reload",
                            ButtonVariant::Secondary,
                            ButtonSize::Xs,
                            Some(Icon::RefreshCw),
                        )
                        .on_click(|_, _, cx| {
                            notify_editor_views(EditorViewKind::Inspector, cx);
                        }),
                    ),
            );
            if !defs.is_empty() || !vals.is_empty() {
                body = body.child(render_script_fields(
                    engine,
                    overlay,
                    text_inputs,
                    hierarchy,
                    uuid,
                    cid,
                    &defs,
                    &vals,
                    set_field.clone(),
                    window,
                    cx,
                ));
            } else if cur_cls != "EMPTY" && !cur_cls.is_empty() {
                body = body.child(
                    div()
                        .text_size(font_xs())
                        .text_color(c(TEXT_MUTED))
                        .child("No serialized fields. Mark fields [SerializeField] or public and Build C#."),
                );
            }
            body.into_any_element()
        }
        "LuaScript" => {
            let scr_h = j.get("scriptHandle").and_then(|v| v.as_u64()).unwrap_or(0);
            let scr_path = j
                .get("scriptPath")
                .and_then(|v| v.as_str())
                .unwrap_or("")
                .to_string();
            let eng = engine.clone();
            let defs = j
                .get("fieldDefs")
                .and_then(|v| v.as_array())
                .cloned()
                .unwrap_or_default();
            let vals = j
                .get("fields")
                .and_then(|v| v.as_object())
                .cloned()
                .unwrap_or_default();
            let mut body = div()
                .flex()
                .flex_col()
                .gap_1()
                .child(crate::ui::asset_slot::ui_asset_slot(
                    format!("{uuid}-lua-h"),
                    "Script",
                    scr_h,
                    &["LuaScript"],
                    true,
                    engine,
                    overlay,
                    move |new_h, cx| {
                        eng.borrow().component_set_json(
                            uuid,
                            cid,
                            &serde_json::json!({ "scriptHandle": new_h }),
                        );
                        notify_editor_views(EditorViewKind::Inspector, cx);
                    },
                ));
            if !scr_path.is_empty() {
                body = body.child(info_kv("Path", scr_path.clone()));
            }
            let lua_field_count = if !defs.is_empty() {
                defs.len()
            } else {
                vals.len()
            };
            let eng_reload = engine.clone();
            let reload_path = scr_path.clone();
            body = body.child(
                div()
                    .mt_1()
                    .flex()
                    .items_center()
                    .justify_between()
                    .text_size(font_xs())
                    .child(
                        div()
                            .font_weight(gpui::FontWeight::SEMIBOLD)
                            .text_color(c(TEXT_SECONDARY))
                            .child(format!("Exposed Fields ({lua_field_count})")),
                    )
                    .when(!scr_path.is_empty(), |d| {
                        d.child(
                            ui_button(
                                ElementId::Name(format!("{uuid}-lua-reload").into()),
                                "Reload",
                                ButtonVariant::Secondary,
                                ButtonSize::Xs,
                                Some(Icon::RefreshCw),
                            )
                            .on_click(move |_, _, cx| {
                                eng_reload.borrow().script_reload_lua_file(&reload_path);
                                notify_editor_views(EditorViewKind::Inspector, cx);
                            }),
                        )
                    }),
            );
            if !defs.is_empty() || !vals.is_empty() {
                body = body.child(render_script_fields(
                    engine,
                    overlay,
                    text_inputs,
                    hierarchy,
                    uuid,
                    cid,
                    &defs,
                    &vals,
                    set_field.clone(),
                    window,
                    cx,
                ));
            } else if !scr_path.is_empty() {
                body = body.child(
                    div()
                        .text_size(font_xs())
                        .text_color(c(TEXT_MUTED))
                        .child("No exposed fields declared in this Lua script."),
                );
            }
            body.into_any_element()
        }
        "Terrain" => {
            let hmap_h = j
                .get("heightmapHandle")
                .and_then(|v| v.as_u64())
                .unwrap_or(0);
            let mat_h = j
                .get("materialHandle")
                .and_then(|v| v.as_u64())
                .unwrap_or(0);
            let eng_hm = engine.clone();
            let eng_mt = engine.clone();
            div()
                .flex()
                .flex_col()
                .gap_1()
                .child(crate::ui::asset_slot::ui_asset_slot(
                    format!("{uuid}-ter-hmap"),
                    "Heightmap",
                    hmap_h,
                    &["Terrain", "Texture"],
                    true,
                    engine,
                    overlay,
                    move |new_h, cx| {
                        eng_hm.borrow().component_set_json(
                            uuid,
                            cid,
                            &serde_json::json!({ "heightmapHandle": new_h }),
                        );
                        notify_editor_views(EditorViewKind::Inspector, cx);
                    },
                ))
                .child(crate::ui::asset_slot::ui_asset_slot(
                    format!("{uuid}-ter-mat"),
                    "Material",
                    mat_h,
                    &["Material"],
                    true,
                    engine,
                    overlay,
                    move |new_h, cx| {
                        eng_mt.borrow().component_set_json(
                            uuid,
                            cid,
                            &serde_json::json!({ "materialHandle": new_h }),
                        );
                        notify_editor_views(EditorViewKind::Inspector, cx);
                    },
                ))
                .child(flt("worldSize", "World Size", 10.0, 10.0, 4000.0))
                .child(flt("maxHeight", "Max Height", 5.0, 1.0, 1000.0))
                .child(flt("noiseFrequency", "Noise Freq", 0.1, 0.01, 10.0))
                .child(int_r("lodLevels", "LOD Levels", 1, 1, 6))
                .child(flt("lodBias", "LOD Bias", 0.25, -4.0, 4.0))
                .child(sw("enableFrustumCulling", "Frustum Culling"))
                .child(sw("enableHiZCulling", "Hi-Z Culling"))
                .child(sw("foliageEnabled", "Foliage Enabled"))
                .into_any_element()
        }
        "ParticleSystem" => {
            let playing = j.get("isPlaying").and_then(|v| v.as_bool()).unwrap_or(true);
            let bm = j.get("blendMode").and_then(|v| v.as_i64()).unwrap_or(0) as usize;
            let eng = engine.clone();
            div()
                .flex()
                .flex_col()
                .gap_1()
                .child(
                    div()
                        .flex()
                        .items_center()
                        .gap_1()
                        .child(act_btn(
                            "ps-pp",
                            if playing { "Pause" } else { "Play" },
                            if playing { "pause" } else { "play" },
                            if playing { Icon::Pause } else { Icon::Play },
                        ))
                        .child(act_btn("ps-fire", "Fire", "preset_fire", Icon::Flame))
                        .child(act_btn("ps-smoke", "Smoke", "preset_smoke", Icon::Wind)),
                )
                .child(enum_row(
                    format!("{uuid}-ps-bm"),
                    "Blend",
                    &["Alpha", "Additive"],
                    bm.min(1),
                    move |idx, cx| {
                        eng.borrow().component_set_json(
                            uuid,
                            cid,
                            &serde_json::json!({ "blendMode": idx }),
                        );
                        notify_editor_views(EditorViewKind::Inspector, cx);
                    },
                ))
                .child(int_r("maxParticles", "Max Particles", 500, 10, 50000))
                .child(flt("emissionRate", "Emission / s", 10.0, 0.0, 5000.0))
                .child(flt("lifetimeMin", "Lifetime Min", 0.2, 0.05, 30.0))
                .child(flt("lifetimeMax", "Lifetime Max", 0.2, 0.05, 30.0))
                .child(flt("drag", "Drag", 0.05, 0.0, 5.0))
                .child(flt("spawnRadius", "Spawn Radius", 0.1, 0.0, 50.0))
                .child(crate::ui::asset_slot::ui_asset_slot(
                    format!("{uuid}-ps-tex"),
                    "Sprite Texture",
                    j.get("textureHandle").and_then(|v| v.as_u64()).unwrap_or(0),
                    &["Texture"],
                    true,
                    engine,
                    overlay,
                    {
                        let eng_t = engine.clone();
                        move |new_h, cx| {
                            eng_t.borrow().component_set_json(
                                uuid,
                                cid,
                                &serde_json::json!({ "textureHandle": new_h }),
                            );
                            notify_editor_views(EditorViewKind::Inspector, cx);
                        }
                    },
                ))
                .child(col("startColor", "Start Color"))
                .child(col("endColor", "End Color"))
                .into_any_element()
        }
        "NetworkIdentity" => div()
            .flex()
            .flex_col()
            .gap_1()
            .child(info_kv(
                "Net ID",
                format!("{}", j.get("netId").and_then(|v| v.as_u64()).unwrap_or(0)),
            ))
            .child(sw("replicate", "Replicate State"))
            .child(sw("isLocalPlayer", "Is Local Player"))
            .into_any_element(),
        "Prefab" => {
            let pf_h = j.get("prefabHandle").and_then(|v| v.as_u64()).unwrap_or(0);
            let eng_a = engine.clone();
            let eng_r = engine.clone();
            let eng_u = engine.clone();
            div()
                .flex()
                .flex_col()
                .gap_1p5()
                .child(crate::ui::asset_slot::ui_asset_slot(
                    format!("{uuid}-pf-asset"),
                    "Prefab Asset",
                    pf_h,
                    &["Prefab"],
                    false,
                    engine,
                    overlay,
                    |_, _| {},
                ))
                .child(
                    div()
                        .flex()
                        .items_center()
                        .gap_1()
                        .child(
                            ui_button(
                                ElementId::Name(format!("{uuid}-pf-apply").into()),
                                "Apply",
                                ButtonVariant::Primary,
                                ButtonSize::Xs,
                                Some(Icon::Check),
                            )
                            .on_click(move |_, _, cx| {
                                eng_a.borrow().apply_prefab(uuid);
                                notify_scene_views(cx);
                            }),
                        )
                        .child(
                            ui_button(
                                ElementId::Name(format!("{uuid}-pf-rev").into()),
                                "Revert",
                                ButtonVariant::Secondary,
                                ButtonSize::Xs,
                                Some(Icon::RefreshCw),
                            )
                            .on_click(move |_, _, cx| {
                                eng_r.borrow().revert_prefab(uuid);
                                notify_scene_views(cx);
                            }),
                        )
                        .child(
                            ui_button(
                                ElementId::Name(format!("{uuid}-pf-unp").into()),
                                "Unpack",
                                ButtonVariant::Ghost,
                                ButtonSize::Xs,
                                Some(Icon::Trash2),
                            )
                            .on_click(move |_, _, cx| {
                                eng_u.borrow().unpack_prefab(uuid);
                                notify_scene_views(cx);
                            }),
                        ),
                )
                .into_any_element()
        }
        "NavMesh" => {
            let built = j.get("isBuilt").and_then(|v| v.as_bool()).unwrap_or(false);
            let nodes = j.get("nodeCount").and_then(|v| v.as_u64()).unwrap_or(0);
            let layer_mask = j
                .get("layerMask")
                .and_then(|v| v.as_u64())
                .unwrap_or(0xFFFF_FFFF) as u32;
            let proj_settings = engine.borrow().project_settings_json();
            let phys = proj_settings.get("physics").cloned().unwrap_or_default();
            let layer_count = phys
                .get("layerCount")
                .and_then(|v| v.as_u64())
                .unwrap_or(16) as usize;
            let layer_names: Vec<String> = phys
                .get("layerNames")
                .and_then(|v| v.as_array())
                .map(|a| {
                    a.iter()
                        .map(|x| x.as_str().unwrap_or("Layer").to_string())
                        .collect()
                })
                .unwrap_or_default();
            let shown_layers = layer_count.clamp(1, 32);
            let sf_all = set_field.clone();
            let sf_none = set_field.clone();
            div()
                .flex()
                .flex_col()
                .gap_1()
                .child(
                    div()
                        .flex()
                        .items_center()
                        .justify_between()
                        .gap_1()
                        .child(ui_badge(
                            if built {
                                format!("Built ({nodes} nodes)")
                            } else {
                                "Unbuilt".to_string()
                            },
                            Some(if built { STATUS_SUCCESS } else { STATUS_INFO }),
                        ))
                        .child(
                            div()
                                .flex()
                                .items_center()
                                .gap_1()
                                .child(act_btn("nm-bake", "Bake", "bake", Icon::Sparkles))
                                .child(act_btn("nm-clear", "Clear", "clear", Icon::Trash2)),
                        ),
                )
                .child(sw("drawDebug", "Draw Debug Grid"))
                .child(sw("autoBakeOnStart", "Auto-Bake on Start"))
                .child(flt("cellSize", "Cell Size", 0.1, 0.1, 5.0))
                .child(flt("agentRadius", "Agent Radius", 0.1, 0.1, 5.0))
                .child(flt("agentHeight", "Agent Height", 0.25, 0.5, 10.0))
                .child(flt("maxSlopeDegrees", "Max Slope (deg)", 5.0, 5.0, 85.0))
                .child(flt("maxStepHeight", "Max Step Height", 0.1, 0.05, 5.0))
                .child(sw("staticOnly", "Static Only"))
                .child(sw("skipSensors", "Skip Sensors"))
                .child(sw("includeWithoutRigidbody", "Include Without Rigidbody"))
                .child(
                    div()
                        .flex()
                        .flex_col()
                        .gap_1()
                        .child(
                            div()
                                .flex()
                                .items_center()
                                .justify_between()
                                .text_size(font_xs())
                                .child(div().text_color(c(TEXT_MUTED)).child("Bake Layers"))
                                .child(
                                    div()
                                        .flex()
                                        .items_center()
                                        .gap_1()
                                        .child(
                                            ui_button(
                                                ElementId::Name(format!("{uuid}-nm-all").into()),
                                                "All",
                                                ButtonVariant::Ghost,
                                                ButtonSize::Xs,
                                                None,
                                            )
                                            .on_click(move |_, _, cx| {
                                                sf_all(
                                                    serde_json::json!({ "layerMask": 0xFFFF_FFFFu32 }),
                                                    cx,
                                                );
                                            }),
                                        )
                                        .child(
                                            ui_button(
                                                ElementId::Name(format!("{uuid}-nm-none").into()),
                                                "None",
                                                ButtonVariant::Ghost,
                                                ButtonSize::Xs,
                                                None,
                                            )
                                            .on_click(move |_, _, cx| {
                                                sf_none(
                                                    serde_json::json!({ "layerMask": 0u32 }),
                                                    cx,
                                                );
                                            }),
                                        ),
                                ),
                        )
                        .child(
                            div()
                                .flex()
                                .flex_wrap()
                                .gap_1()
                                .children((0..shown_layers).map(|i| {
                                    let name = layer_names
                                        .get(i)
                                        .cloned()
                                        .unwrap_or_else(|| format!("L{i}"));
                                    let active = (layer_mask & (1u32 << i)) != 0;
                                    let next_mask = if active {
                                        layer_mask & !(1u32 << i)
                                    } else {
                                        layer_mask | (1u32 << i)
                                    };
                                    let sf_l = set_field.clone();
                                    div()
                                        .id(ElementId::Name(format!("{uuid}-nm-l-{i}").into()))
                                        .h(px(20.0))
                                        .px_1p5()
                                        .rounded(px(RADIUS_SM))
                                        .bg(c(if active {
                                            crate::ui::theme::PRIMARY_BG
                                        } else {
                                            BTN_BG
                                        }))
                                        .border_1()
                                        .border_color(c(BORDER))
                                        .hover(|s| s.border_color(c(TEXT_SECONDARY)))
                                        .flex()
                                        .items_center()
                                        .gap_1()
                                        .cursor_pointer()
                                        .text_size(font_xs())
                                        .text_color(c(if active {
                                            crate::ui::theme::PRIMARY_FG
                                        } else {
                                            TEXT_SECONDARY
                                        }))
                                        .on_click(move |_, _, cx| {
                                            sf_l(
                                                serde_json::json!({ "layerMask": next_mask }),
                                                cx,
                                            );
                                        })
                                        .child(format!("{i}: {name}"))
                                })),
                        ),
                )
                .child(v3("boundsMin", "Bounds Min", 1.0))
                .child(v3("boundsMax", "Bounds Max", 1.0))
                .into_any_element()
        }
        "NavAgent" => div()
            .flex()
            .flex_col()
            .gap_1()
            .child(flt("radius", "Radius", 0.1, 0.1, 5.0))
            .child(flt("height", "Height", 0.25, 0.5, 10.0))
            .child(flt("maxSpeed", "Max Speed", 0.5, 0.1, 50.0))
            .child(flt("acceleration", "Acceleration", 1.0, 0.5, 100.0))
            .child(flt("stoppingDistance", "Stopping Distance", 0.1, 0.0, 10.0))
            .child(flt("avoidanceWeight", "Avoidance Weight", 0.1, 0.0, 1.0))
            .child(sw("autoRotate", "Auto Rotate"))
            .child(sw("useRootMotion", "Use Root Motion"))
            .child(sw("drawDebug", "Draw Path"))
            .into_any_element(),
        "BehaviorTree" => {
            let tree_name = j
                .get("treeName")
                .and_then(|v| v.as_str())
                .unwrap_or("DefaultAI")
                .to_string();
            let sf_tn = set_field.clone();
            let sf_p1 = set_field.clone();
            let sf_p2 = set_field.clone();
            let sf_p3 = set_field.clone();
            div()
                .flex()
                .flex_col()
                .gap_1()
                .child(sw("enabled", "Enabled"))
                .child(sw("autoUpdatePerception", "Auto Perception"))
                .child(text_row(
                    text_inputs,
                    format!("{uuid}-{cid}-treeName"),
                    "Tree Name",
                    &tree_name,
                    "DefaultAI",
                    window,
                    cx,
                    move |next, cx| {
                        sf_tn(serde_json::json!({ "treeName": next }), cx);
                    },
                ))
                .child(
                    div()
                        .flex()
                        .items_center()
                        .gap_1()
                        .child(
                            segmented_pill(
                                ElementId::Name(format!("{uuid}-bt-def").into()),
                                "Default",
                                None,
                                tree_name == "DefaultAI",
                            )
                            .on_click(move |_, _, cx| {
                                sf_p1(serde_json::json!({ "treeName": "DefaultAI" }), cx);
                            }),
                        )
                        .child(
                            segmented_pill(
                                ElementId::Name(format!("{uuid}-bt-patrol").into()),
                                "Patrol",
                                None,
                                tree_name == "PatrolAI",
                            )
                            .on_click(move |_, _, cx| {
                                sf_p2(serde_json::json!({ "treeName": "PatrolAI" }), cx);
                            }),
                        )
                        .child(
                            segmented_pill(
                                ElementId::Name(format!("{uuid}-bt-chase").into()),
                                "Chase",
                                None,
                                tree_name == "ChaseAI",
                            )
                            .on_click(move |_, _, cx| {
                                sf_p3(serde_json::json!({ "treeName": "ChaseAI" }), cx);
                            }),
                        ),
                )
                .child(flt("tickInterval", "Tick Interval", 0.05, 0.0, 10.0))
                .child(flt("sightRange", "Sight Range", 0.5, 0.0, 200.0))
                .child(flt("sightHalfAngleDeg", "Sight Half Angle", 1.0, 1.0, 180.0))
                .child(flt("eyeHeight", "Eye Height", 0.05, 0.0, 10.0))
                .child(flt("targetHeightOffset", "Target Height Offset", 0.05, 0.0, 10.0))
                .child(flt("hearingRange", "Hearing Range", 0.5, 0.0, 200.0))
                .child(flt("alertDecaySeconds", "Alert Decay (s)", 0.2, 0.1, 60.0))
                .child(flt("soundDecaySeconds", "Sound Decay (s)", 0.2, 0.1, 60.0))
                .into_any_element()
        }
        "VirtualCamera" => {
            let mode = j.get("mode").and_then(|v| v.as_i64()).unwrap_or(0) as usize;
            let curve = j.get("blendCurve").and_then(|v| v.as_i64()).unwrap_or(1) as usize;
            let follow_id = j.get("followTargetUUID").and_then(|v| v.as_u64()).unwrap_or(0);
            let look_id = j.get("lookAtTargetUUID").and_then(|v| v.as_u64()).unwrap_or(0);
            let sf_mode = set_field.clone();
            let sf_curve = set_field.clone();
            let sf_follow = set_field.clone();
            let sf_look = set_field.clone();
            div()
                .flex()
                .flex_col()
                .gap_1()
                .child(sw("active", "Active"))
                .child(int_r("priority", "Priority", 1, -1000, 1000))
                .child(enum_row(
                    format!("{uuid}-vcam-mode"),
                    "Mode",
                    &["Orbit", "FP", "LockOn", "Fixed", "Rail"],
                    mode,
                    move |idx, cx| {
                        sf_mode(serde_json::json!({ "mode": idx as i32 }), cx);
                    },
                ))
                .child(flt("fov", "FOV", 1.0, 10.0, 150.0))
                .child(flt("dynamicFovOffset", "FOV Offset", 0.5, -45.0, 45.0))
                .child(flt("nearClip", "Near Clip", 0.05, 0.01, 50.0))
                .child(flt("farClip", "Far Clip", 10.0, 1.0, 100000.0))
                .child(flt("blendDuration", "Blend (s)", 0.05, 0.0, 10.0))
                .child(enum_row(
                    format!("{uuid}-vcam-curve"),
                    "Blend Curve",
                    &["Linear", "EaseIO", "CubicOut", "Smooth"],
                    curve,
                    move |idx, cx| {
                        sf_curve(serde_json::json!({ "blendCurve": idx as i32 }), cx);
                    },
                ))
                .child(entity_picker_row(
                    format!("{uuid}-vcam-follow"),
                    "Follow",
                    follow_id,
                    Some(uuid),
                    hierarchy,
                    move |next_id, cx| {
                        sf_follow(serde_json::json!({ "followTargetUUID": next_id }), cx);
                    },
                ))
                .child(entity_picker_row(
                    format!("{uuid}-vcam-look"),
                    "Look At",
                    look_id,
                    Some(uuid),
                    hierarchy,
                    move |next_id, cx| {
                        sf_look(serde_json::json!({ "lookAtTargetUUID": next_id }), cx);
                    },
                ))
                .child(v3("followOffset", "Follow Offset", 0.1))
                .child(flt("damping", "Damping", 0.5, 0.0, 100.0))
                .child(flt("yaw", "Yaw", 1.0, -3600.0, 3600.0))
                .child(flt("pitch", "Pitch", 1.0, -89.0, 89.0))
                .into_any_element()
        }
        "SpringArm" => {
            div()
                .flex()
                .flex_col()
                .gap_1()
                .child(flt("targetArmLength", "Target Length", 0.1, 0.1, 50.0))
                .child(flt("probeRadius", "Probe Radius", 0.02, 0.02, 2.0))
                .child(flt("pullInSpeed", "Pull-In Speed", 1.0, 0.1, 100.0))
                .child(flt("easeOutSpeed", "Ease-Out Speed", 0.5, 0.1, 100.0))
                .child(flt("minDitherDistance", "Dither Dist", 0.1, 0.0, 10.0))
                .child(v3("socketOffset", "Socket Offset", 0.05))
                .into_any_element()
        }
        "TimeDilation" => {
            let grp = j.get("group").and_then(|v| v.as_i64()).unwrap_or(0) as usize;
            let sf_grp = set_field.clone();
            div()
                .flex()
                .flex_col()
                .gap_1()
                .child(flt("localTimeScale", "Time Scale", 0.05, 0.0, 4.0))
                .child(enum_row(
                    format!("{uuid}-td-group"),
                    "Time Group",
                    &["Default", "Player", "Enemy", "VFX", "UI", "Camera"],
                    grp,
                    move |idx, cx| {
                        sf_grp(serde_json::json!({ "group": idx as i32 }), cx);
                    },
                ))
                .into_any_element()
        }
        "GameplayTag" => {
            let csv = j
                .get("tagsCsv")
                .and_then(|v| v.as_str())
                .unwrap_or("")
                .to_string();
            let sf_tags = set_field.clone();
            div()
                .flex()
                .flex_col()
                .gap_1()
                .child(text_row(
                    text_inputs,
                    format!("{uuid}-gtag-csv"),
                    "Tags (CSV)",
                    &csv,
                    "State.Grounded,Faction.Player",
                    window,
                    cx,
                    move |next, cx| {
                        sf_tags(serde_json::json!({ "tagsCsv": next }), cx);
                    },
                ))
                .into_any_element()
        }
        "VfxEffect" => {
            let fx_h = j.get("effectHandle").and_then(|v| v.as_u64()).unwrap_or(0);
            let eng = engine.clone();
            div()
                .flex()
                .flex_col()
                .gap_1()
                .child(crate::ui::asset_slot::ui_asset_slot(
                    format!("{uuid}-vfx-fx"),
                    "Effekseer (.efk / .efkefc / .ixvfx)",
                    fx_h,
                    &["VfxEffect"],
                    true,
                    engine,
                    overlay,
                    move |new_h, cx| {
                        eng.borrow().component_set_json(
                            uuid,
                            cid,
                            &serde_json::json!({ "effectHandle": new_h }),
                        );
                        notify_editor_views(EditorViewKind::Inspector, cx);
                    },
                ))
                .child(sw("playOnStart", "Play On Start"))
                .child(sw("loop", "Loop"))
                .child(sw("autoDestroy", "Auto Destroy"))
                .child(flt("speed", "Speed", 0.05, 0.0, 10.0))
                .child(flt("scale", "Scale", 0.05, 0.01, 50.0))
                .child(col("tint", "Tint"))
                .into_any_element()
        }
        "TrailRenderer" => {
            let tex_h = j.get("textureHandle").and_then(|v| v.as_u64()).unwrap_or(0);
            let sock = j
                .get("socketName")
                .and_then(|v| v.as_str())
                .unwrap_or("")
                .to_string();
            let eng = engine.clone();
            let sf_sock = set_field.clone();
            div()
                .flex()
                .flex_col()
                .gap_1()
                .child(sw("emitting", "Emitting"))
                .child(sw("additive", "Additive Blend"))
                .child(flt("lifetime", "Lifetime (s)", 0.02, 0.01, 5.0))
                .child(flt("minVertexDistance", "Min Vertex Dist", 0.01, 0.001, 2.0))
                .child(flt("startWidth", "Start Width", 0.02, 0.0, 5.0))
                .child(flt("endWidth", "End Width", 0.02, 0.0, 5.0))
                .child(col("startColor", "Start Color"))
                .child(col("endColor", "End Color"))
                .child(int_r("maxPoints", "Max Points", 1, 2, 256))
                .child(text_row(
                    text_inputs,
                    format!("{uuid}-trail-sock"),
                    "Socket Name",
                    &sock,
                    "weapon_tip",
                    window,
                    cx,
                    move |next, cx| {
                        sf_sock(serde_json::json!({ "socketName": next }), cx);
                    },
                ))
                .child(v3("offset", "Local Offset", 0.05))
                .child(crate::ui::asset_slot::ui_asset_slot(
                    format!("{uuid}-trail-tex"),
                    "Texture",
                    tex_h,
                    &["Texture"],
                    true,
                    engine,
                    overlay,
                    move |new_h, cx| {
                        eng.borrow().component_set_json(
                            uuid,
                            cid,
                            &serde_json::json!({ "textureHandle": new_h }),
                        );
                        notify_editor_views(EditorViewKind::Inspector, cx);
                    },
                ))
                .into_any_element()
        }
        "AudioReverbZone" => div()
            .flex()
            .flex_col()
            .gap_1()
            .child(sw("enabled", "Enabled"))
            .child(flt("minDistance", "Min Distance", 0.5, 0.0, 500.0))
            .child(flt("maxDistance", "Max Distance", 0.5, 0.1, 1000.0))
            .child(flt("decayTime", "Decay Time (ms)", 50.0, 100.0, 20000.0))
            .child(flt("earlyDelay", "Early Delay (ms)", 5.0, 0.0, 300.0))
            .child(flt("lateDelay", "Late Delay (ms)", 5.0, 0.0, 100.0))
            .child(flt("highCut", "High Cut (Hz)", 100.0, 20.0, 20000.0))
            .child(flt("diffusion", "Diffusion (%)", 2.0, 0.0, 100.0))
            .child(flt("density", "Density (%)", 2.0, 0.0, 100.0))
            .child(flt("wetLevel", "Wet Level (dB)", 1.0, -80.0, 20.0))
            .child(flt("dryLevel", "Dry Level (dB)", 1.0, -80.0, 20.0))
            .child(int_r("priority", "Priority", 1, -100, 100))
            .into_any_element(),
        "SaveableEntity" => {
            let key = j
                .get("saveKey")
                .and_then(|v| v.as_str())
                .unwrap_or("")
                .to_string();
            let sf_key = set_field.clone();
            div()
                .flex()
                .flex_col()
                .gap_1()
                .child(text_row(
                    text_inputs,
                    format!("{uuid}-save-key"),
                    "Save Key",
                    &key,
                    "(auto UUID)",
                    window,
                    cx,
                    move |next, cx| {
                        sf_key(serde_json::json!({ "saveKey": next }), cx);
                    },
                ))
                .child(sw("saveTransform", "Save Transform"))
                .child(sw("saveVisibility", "Save Visibility"))
                .child(sw("saveTags", "Save Tags"))
                .into_any_element()
        }
        "StreamingVolume" => {
            let cell_str = j
                .get("targetCellId")
                .and_then(|v| v.as_u64())
                .unwrap_or(0)
                .to_string();
            let sf_cell = set_field.clone();
            div()
                .flex()
                .flex_col()
                .gap_1()
                .child(text_row(
                    text_inputs,
                    format!("{uuid}-stream-cell"),
                    "Target Cell ID",
                    &cell_str,
                    "0",
                    window,
                    cx,
                    move |next, cx| {
                        let parsed = next.trim().parse::<u64>().unwrap_or(0);
                        sf_cell(serde_json::json!({ "targetCellId": parsed }), cx);
                    },
                ))
                .child(sw("loadOnEnter", "Load On Enter"))
                .child(sw("unloadOnExit", "Unload On Exit"))
                .child(flt("triggerRadius", "Trigger Radius", 0.5, 0.1, 500.0))
                .into_any_element()
        }
        _ => return None,
    };

    Some(el)
}

fn bool_row(
    id: String,
    label: &'static str,
    val: bool,
    on_toggle: impl Fn(bool, &mut App) + 'static,
) -> AnyElement {
    div()
        .h(px(22.0))
        .flex()
        .items_center()
        .justify_between()
        .text_size(font_xs())
        .text_color(c(TEXT_SECONDARY))
        .child(label)
        .child(ui_switch(ElementId::Name(id.into()), val, move |_, cx| {
            on_toggle(!val, cx);
        }))
        .into_any_element()
}

// Numeric property fields share the same compact row as integer fields.
// The drag control handles input while the caller applies the new value.
fn step_f32_row(
    id: String,
    label: &'static str,
    val: f32,
    step: f32,
    min_v: f32,
    max_v: f32,
    on_change: impl Fn(f32, &mut App) + Clone + 'static,
) -> AnyElement {
    crate::ui::property_row::compact_property_row(
        label,
        crate::ui::drag_number::ui_drag_number(
            id,
            val,
            step,
            min_v,
            max_v,
            "",
            Some(92.0),
            false,
            on_change,
        ),
    )
}

fn step_i64_row(
    id: String,
    label: &'static str,
    val: i64,
    step: i64,
    min_v: i64,
    max_v: i64,
    on_change: impl Fn(i64, &mut App) + Clone + 'static,
) -> AnyElement {
    crate::ui::property_row::compact_property_row(
        label,
        crate::ui::drag_number::ui_drag_number(
            id,
            val as f32,
            step.max(1) as f32,
            min_v as f32,
            max_v as f32,
            "",
            Some(92.0),
            true,
            move |next, cx| {
                on_change((next.round() as i64).clamp(min_v, max_v), cx);
            },
        ),
    )
}

fn vec3_row(
    id: String,
    label: &'static str,
    val: [f32; 3],
    step: f32,
    on_change: impl Fn([f32; 3], &mut App) + Clone + 'static,
) -> AnyElement {
    let axes = [("X", AXIS_X), ("Y", AXIS_Y), ("Z", AXIS_Z)];
    div()
        .flex()
        .items_center()
        .justify_between()
        .gap_2()
        .child(
            div()
                .w(px(62.0))
                .flex_shrink_0()
                .text_size(font_xs())
                .text_color(c(TEXT_MUTED))
                .truncate()
                .child(label),
        )
        .child(
            div()
                .flex_1()
                .min_w_0()
                .flex()
                .items_center()
                .gap_1()
                .children(axes.iter().enumerate().map(|(axis, &(lbl, color))| {
                    let cb = on_change.clone();
                    let cb_rst = on_change.clone();
                    div()
                        .flex_1()
                        .min_w_0()
                        .flex()
                        .items_center()
                        .gap_0p5()
                        .child(render_axis_tag(lbl, color, move |_, cx| {
                            let mut out = val;
                            out[axis] = 0.0;
                            cb_rst(out, cx);
                        }))
                        .child(crate::ui::drag_number::ui_drag_number(
                            format!("{id}-{axis}"),
                            val[axis],
                            step,
                            -1_000_000.0,
                            1_000_000.0,
                            "",
                            None,
                            false,
                            move |next, cx| {
                                let mut out = val;
                                out[axis] = next;
                                cb(out, cx);
                            },
                        ))
                })),
        )
        .into_any_element()
}

fn enum_row(
    id: String,
    label: &'static str,
    opts: &[&'static str],
    active: usize,
    on_pick: impl Fn(usize, &mut App) + Clone + 'static,
) -> AnyElement {
    div()
        .flex()
        .items_center()
        .justify_between()
        .gap_1()
        .child(
            div()
                .text_size(font_xs())
                .text_color(c(TEXT_MUTED))
                .child(label),
        )
        .child(
            div()
                .flex()
                .gap_0p5()
                .children(opts.iter().enumerate().map(|(i, lbl)| {
                    let cb = on_pick.clone();
                    segmented_pill(
                        ElementId::Name(format!("{id}-{i}").into()),
                        *lbl,
                        None,
                        active == i,
                    )
                    .on_click(move |_, _, cx| cb(i, cx))
                })),
        )
        .into_any_element()
}

fn extract_vec3(v: &Value, key: &str, default: [f32; 3]) -> [f32; 3] {
    let Some(a) = v.get(key).and_then(|x| x.as_array()) else {
        return default;
    };
    [
        a.first()
            .and_then(|x| x.as_f64())
            .unwrap_or(default[0] as f64) as f32,
        a.get(1)
            .and_then(|x| x.as_f64())
            .unwrap_or(default[1] as f64) as f32,
        a.get(2)
            .and_then(|x| x.as_f64())
            .unwrap_or(default[2] as f64) as f32,
    ]
}

fn extract_vec4(v: &Value, key: &str, default: [f32; 4]) -> [f32; 4] {
    let Some(a) = v.get(key).and_then(|x| x.as_array()) else {
        return default;
    };
    [
        a.first()
            .and_then(|x| x.as_f64())
            .unwrap_or(default[0] as f64) as f32,
        a.get(1)
            .and_then(|x| x.as_f64())
            .unwrap_or(default[1] as f64) as f32,
        a.get(2)
            .and_then(|x| x.as_f64())
            .unwrap_or(default[2] as f64) as f32,
        a.get(3)
            .and_then(|x| x.as_f64())
            .unwrap_or(default[3] as f64) as f32,
    ]
}

fn flatten_entities(nodes: &[HierarchyNodeJson], exclude: Option<u64>, out: &mut Vec<(u64, String)>) {
    for n in nodes {
        if n.raw_id != 0 && Some(n.raw_id) != exclude {
            out.push((n.raw_id, n.name.clone()));
        }
        flatten_entities(&n.children, exclude, out);
    }
}

/// Reusable text property row backed by a persistent `TextInput` entity map.
#[allow(clippy::too_many_arguments)]
pub fn text_row(
    text_inputs: &TextInputMap,
    key: String,
    label: impl Into<String>,
    current: &str,
    placeholder: &str,
    window: &Window,
    cx: &mut App,
    on_commit: impl Fn(String, &mut App) + Clone + 'static,
) -> AnyElement {
    let input_ent = {
        let mut map = text_inputs.borrow_mut();
        if let Some((prev, ent)) = map.get_mut(&key) {
            if prev != current && !ent.read(cx).focus_handle.is_focused(window) {
                ent.update(cx, |ti, _| ti.set_value(current.to_string()));
                *prev = current.to_string();
            }
            ent.clone()
        } else {
            let init = current.to_string();
            let ph = placeholder.to_string();
            let cb = on_commit.clone();
            let ent = cx.new(|cx| {
                TextInput::new(ph, cx)
                    .with_value(init)
                    .with_compact(true)
                    .on_submit(move |val, _, cx| {
                        cb(val.to_string(), cx);
                    })
            });
            map.insert(key, (current.to_string(), ent.clone()));
            ent
        }
    };
    crate::ui::property_row::compact_property_row(label, input_ent)
}

fn entity_picker_row(
    id: String,
    label: impl Into<String>,
    selected_uuid: u64,
    exclude_uuid: Option<u64>,
    hierarchy: &[HierarchyNodeJson],
    on_pick: impl Fn(u64, &mut App) + Clone + 'static,
) -> AnyElement {
    let label_str = label.into();
    let mut choices = vec![(0u64, "None".to_string())];
    flatten_entities(hierarchy, exclude_uuid, &mut choices);
    let cur_idx = choices
        .iter()
        .position(|(u, _)| *u == selected_uuid)
        .unwrap_or(0);
    let cur_label = choices[cur_idx].1.clone();
    let choices_prev = choices.clone();
    let choices_next = choices;
    let on_prev = on_pick.clone();
    let on_next = on_pick;
    div()
        .h(px(22.0))
        .flex()
        .items_center()
        .justify_between()
        .gap_1()
        .text_size(font_xs())
        .child(div().text_color(c(TEXT_MUTED)).child(label_str))
        .child(
            div()
                .flex()
                .items_center()
                .gap_1()
                .child(
                    ui_button(
                        ElementId::Name(format!("{id}-prev").into()),
                        "<",
                        ButtonVariant::Secondary,
                        ButtonSize::Xs,
                        None,
                    )
                    .on_click(move |_, _, cx| {
                        let next = (cur_idx + choices_prev.len() - 1) % choices_prev.len();
                        on_prev(choices_prev[next].0, cx);
                    }),
                )
                .child(
                    div()
                        .max_w(px(110.0))
                        .truncate()
                        .text_color(c(TEXT_SECONDARY))
                        .child(cur_label),
                )
                .child(
                    ui_button(
                        ElementId::Name(format!("{id}-next").into()),
                        ">",
                        ButtonVariant::Secondary,
                        ButtonSize::Xs,
                        None,
                    )
                    .on_click(move |_, _, cx| {
                        let next = (cur_idx + 1) % choices_next.len();
                        on_next(choices_next[next].0, cx);
                    }),
                ),
        )
        .into_any_element()
}

fn vec2_row(
    id: String,
    label: impl Into<String>,
    val: [f32; 2],
    step: f32,
    on_change: impl Fn([f32; 2], &mut App) + Clone + 'static,
) -> AnyElement {
    let axes = [("X", AXIS_X), ("Y", AXIS_Y)];
    div()
        .flex()
        .items_center()
        .justify_between()
        .gap_2()
        .child(
            div()
                .w(px(62.0))
                .flex_shrink_0()
                .text_size(font_xs())
                .text_color(c(TEXT_MUTED))
                .truncate()
                .child(label.into()),
        )
        .child(
            div()
                .flex_1()
                .min_w_0()
                .flex()
                .items_center()
                .gap_1()
                .children(axes.iter().enumerate().map(|(axis, &(lbl, color))| {
                    let cb = on_change.clone();
                    let cb_rst = on_change.clone();
                    div()
                        .flex_1()
                        .min_w_0()
                        .flex()
                        .items_center()
                        .gap_0p5()
                        .child(render_axis_tag(lbl, color, move |_, cx| {
                            let mut out = val;
                            out[axis] = 0.0;
                            cb_rst(out, cx);
                        }))
                        .child(crate::ui::drag_number::ui_drag_number(
                            format!("{id}-{axis}"),
                            val[axis],
                            step,
                            -1_000_000.0,
                            1_000_000.0,
                            "",
                            None,
                            false,
                            move |next, cx| {
                                let mut out = val;
                                out[axis] = next;
                                cb(out, cx);
                            },
                        ))
                })),
        )
        .into_any_element()
}

fn vec4_row(
    id: String,
    label: impl Into<String>,
    val: [f32; 4],
    step: f32,
    on_change: impl Fn([f32; 4], &mut App) + Clone + 'static,
) -> AnyElement {
    let axes = [("X", AXIS_X), ("Y", AXIS_Y), ("Z", AXIS_Z), ("W", AXIS_W)];
    div()
        .flex()
        .flex_col()
        .gap_0p5()
        .child(
            div()
                .text_size(font_xs())
                .text_color(c(TEXT_MUTED))
                .child(label.into()),
        )
        .child(
            div()
                .flex()
                .items_center()
                .gap_1()
                .children(axes.iter().enumerate().map(|(axis, &(lbl, color))| {
                    let cb = on_change.clone();
                    let cb_rst = on_change.clone();
                    div()
                        .flex_1()
                        .min_w_0()
                        .flex()
                        .items_center()
                        .gap_0p5()
                        .child(render_axis_tag(lbl, color, move |_, cx| {
                            let mut out = val;
                            out[axis] = 0.0;
                            cb_rst(out, cx);
                        }))
                        .child(crate::ui::drag_number::ui_drag_number(
                            format!("{id}-{axis}"),
                            val[axis],
                            step,
                            -1_000_000.0,
                            1_000_000.0,
                            "",
                            None,
                            false,
                            move |next, cx| {
                                let mut out = val;
                                out[axis] = next;
                                cb(out, cx);
                            },
                        ))
                })),
        )
        .into_any_element()
}

/// Reusable typed field renderer shared by C# `ScriptComponent` and `LuaScriptComponent`.
///
/// Consumes `fieldDefs` metadata and the current `fields` JSON map, emitting an
/// appropriate control per field type (`Bool`, `Int`, `Float`, `String`, `Vector2/3/4`,
/// `Color`, `Enum`, `Asset`, `Entity`) and patching only the mutated field key.
#[allow(clippy::too_many_arguments)]
pub fn render_script_fields(
    engine: &Rc<RefCell<EngineBridge>>,
    overlay: &Rc<RefCell<OverlayState>>,
    text_inputs: &TextInputMap,
    hierarchy: &[HierarchyNodeJson],
    uuid: u64,
    cid: i32,
    field_defs: &[Value],
    field_values: &serde_json::Map<String, Value>,
    set_component: impl Fn(Value, &mut App) + Clone + 'static,
    window: &Window,
    cx: &mut App,
) -> AnyElement {
    let mut rows: Vec<AnyElement> = Vec::new();
    let mut items: Vec<(String, Value)> = Vec::new();

    if !field_defs.is_empty() {
        for d in field_defs {
            if let Some(name) = d.get("name").and_then(|v| v.as_str()) {
                items.push((name.to_string(), d.clone()));
            }
        }
    } else {
        for (name, val) in field_values {
            let inferred = if val.is_boolean() {
                "Bool"
            } else if val.is_i64() || val.is_u64() {
                "Int"
            } else if val.is_f64() {
                "Float"
            } else if val.is_string() {
                "String"
            } else if let Some(arr) = val.as_array() {
                match arr.len() {
                    2 => "Vector2",
                    3 => "Vector3",
                    4 => "Vector4",
                    _ => "String",
                }
            } else {
                "String"
            };
            items.push((
                name.clone(),
                serde_json::json!({ "name": name, "type": inferred }),
            ));
        }
    }

    for (name, def) in items {
        let ftype = def.get("type").and_then(|v| v.as_str()).unwrap_or("String");
        let cur = field_values
            .get(&name)
            .or_else(|| def.get("defaultValue"))
            .cloned()
            .unwrap_or(Value::Null);
        let speed = def.get("speed").and_then(|v| v.as_f64()).unwrap_or(0.05) as f32;
        let has_min = def.get("hasMin").and_then(|v| v.as_bool()).unwrap_or(false);
        let has_max = def.get("hasMax").and_then(|v| v.as_bool()).unwrap_or(false);
        let min_v = if has_min {
            def.get("minValue")
                .and_then(|v| v.as_f64())
                .unwrap_or(-1_000_000.0) as f32
        } else {
            -1_000_000.0
        };
        let max_v = if has_max {
            def.get("maxValue")
                .and_then(|v| v.as_f64())
                .unwrap_or(1_000_000.0) as f32
        } else {
            1_000_000.0
        };
        let ui_type = def
            .get("uiType")
            .and_then(|v| v.as_str())
            .unwrap_or("Default");
        let field_id = format!("{uuid}-{cid}-sf-{name}");
        let name_cb = name.clone();
        let sc = set_component.clone();
        let emit_field = move |val: Value, cx: &mut App| {
            let mut obj = serde_json::Map::new();
            obj.insert(name_cb.clone(), val);
            sc(serde_json::json!({ "fields": Value::Object(obj) }), cx);
        };
        let label_static: String = if ui_type == "Slider" && has_min && has_max {
            format!("{name} [{min_v:.0}..{max_v:.0}]")
        } else {
            name.clone()
        };

        let row = match ftype {
            "Bool" => {
                let b = cur.as_bool().unwrap_or(false);
                div()
                    .h(px(22.0))
                    .flex()
                    .items_center()
                    .justify_between()
                    .text_size(font_xs())
                    .text_color(c(TEXT_SECONDARY))
                    .child(label_static)
                    .child(ui_switch(ElementId::Name(field_id.into()), b, move |_, cx| {
                        emit_field(Value::Bool(!b), cx);
                    }))
                    .into_any_element()
            }
            "Int" | "Byte" | "SByte" | "Short" | "UShort" | "UInt" | "Long" | "ULong" => {
                let v = cur.as_i64().unwrap_or(0);
                let mn = min_v.max(i32::MIN as f32) as i64;
                let mx = max_v.min(i32::MAX as f32) as i64;
                crate::ui::property_row::compact_property_row(
                    label_static,
                    crate::ui::drag_number::ui_drag_number(
                        field_id,
                        v as f32,
                        1.0,
                        mn as f32,
                        mx as f32,
                        "",
                        Some(92.0),
                        true,
                        move |next, cx| {
                            emit_field(serde_json::json!(next.round() as i64), cx);
                        },
                    ),
                )
            }
            "Float" | "Double" => {
                let v = cur.as_f64().unwrap_or(0.0) as f32;
                crate::ui::property_row::compact_property_row(
                    label_static,
                    crate::ui::drag_number::ui_drag_number(
                        field_id,
                        v,
                        speed.max(0.001),
                        min_v,
                        max_v,
                        "",
                        Some(92.0),
                        false,
                        move |next, cx| {
                            emit_field(serde_json::json!(next), cx);
                        },
                    ),
                )
            }
            "String" => {
                let s = cur.as_str().unwrap_or("").to_string();
                text_row(
                    text_inputs,
                    field_id,
                    label_static,
                    &s,
                    "Text...",
                    window,
                    cx,
                    move |next, cx| {
                        emit_field(Value::String(next), cx);
                    },
                )
            }
            "Vector2" => {
                let arr = cur.as_array();
                let v = [
                    arr.and_then(|a| a.first()).and_then(|x| x.as_f64()).unwrap_or(0.0) as f32,
                    arr.and_then(|a| a.get(1)).and_then(|x| x.as_f64()).unwrap_or(0.0) as f32,
                ];
                vec2_row(field_id, label_static, v, speed.max(0.01), move |next, cx| {
                    emit_field(serde_json::json!(next), cx);
                })
            }
            "Vector3" => {
                let arr = cur.as_array();
                let v = [
                    arr.and_then(|a| a.first()).and_then(|x| x.as_f64()).unwrap_or(0.0) as f32,
                    arr.and_then(|a| a.get(1)).and_then(|x| x.as_f64()).unwrap_or(0.0) as f32,
                    arr.and_then(|a| a.get(2)).and_then(|x| x.as_f64()).unwrap_or(0.0) as f32,
                ];
                let axes = [("X", AXIS_X), ("Y", AXIS_Y), ("Z", AXIS_Z)];
                div()
                    .flex()
                    .items_center()
                    .justify_between()
                    .gap_2()
                    .child(
                        div()
                            .w(px(62.0))
                            .flex_shrink_0()
                            .text_size(font_xs())
                            .text_color(c(TEXT_MUTED))
                            .truncate()
                            .child(label_static),
                    )
                    .child(
                        div()
                            .flex_1()
                            .min_w_0()
                            .flex()
                            .items_center()
                            .gap_1()
                            .children(axes.iter().enumerate().map(|(axis, &(lbl, color))| {
                                let ef = emit_field.clone();
                                let ef_rst = emit_field.clone();
                                div()
                                    .flex_1()
                                    .min_w_0()
                                    .flex()
                                    .items_center()
                                    .gap_0p5()
                                    .child(render_axis_tag(lbl, color, move |_, cx| {
                                        let mut out = v;
                                        out[axis] = 0.0;
                                        ef_rst(serde_json::json!(out), cx);
                                    }))
                                    .child(crate::ui::drag_number::ui_drag_number(
                                        format!("{field_id}-{axis}"),
                                        v[axis],
                                        speed.max(0.01),
                                        -1_000_000.0,
                                        1_000_000.0,
                                        "",
                                        None,
                                        false,
                                        move |next, cx| {
                                            let mut out = v;
                                            out[axis] = next;
                                            ef(serde_json::json!(out), cx);
                                        },
                                    ))
                            })),
                    )
                    .into_any_element()
            }
            "Vector4" => {
                let arr = cur.as_array();
                let v = [
                    arr.and_then(|a| a.first()).and_then(|x| x.as_f64()).unwrap_or(0.0) as f32,
                    arr.and_then(|a| a.get(1)).and_then(|x| x.as_f64()).unwrap_or(0.0) as f32,
                    arr.and_then(|a| a.get(2)).and_then(|x| x.as_f64()).unwrap_or(0.0) as f32,
                    arr.and_then(|a| a.get(3)).and_then(|x| x.as_f64()).unwrap_or(1.0) as f32,
                ];
                vec4_row(field_id, label_static, v, speed.max(0.01), move |next, cx| {
                    emit_field(serde_json::json!(next), cx);
                })
            }
            "Color" => {
                let arr = cur.as_array();
                let rgba = [
                    arr.and_then(|a| a.first()).and_then(|x| x.as_f64()).unwrap_or(1.0) as f32,
                    arr.and_then(|a| a.get(1)).and_then(|x| x.as_f64()).unwrap_or(1.0) as f32,
                    arr.and_then(|a| a.get(2)).and_then(|x| x.as_f64()).unwrap_or(1.0) as f32,
                    arr.and_then(|a| a.get(3)).and_then(|x| x.as_f64()).unwrap_or(1.0) as f32,
                ];
                let ov = overlay.clone();
                div()
                    .h(px(22.0))
                    .flex()
                    .items_center()
                    .justify_between()
                    .text_size(font_xs())
                    .child(div().text_color(c(TEXT_MUTED)).child(label_static))
                    .child(color_swatch(
                        ElementId::Name(field_id.into()),
                        rgba,
                        move |pos, _, cx| {
                            let ef = emit_field.clone();
                            ov.borrow_mut().open_color_picker(
                                pos,
                                rgba,
                                true,
                                Rc::new(move |next_rgba, cx| {
                                    ef(serde_json::json!(next_rgba), cx);
                                }),
                                cx,
                            );
                            notify_overlay_views(cx);
                        },
                    ))
                    .into_any_element()
            }
            "Enum" => {
                let enum_names: Vec<String> = def
                    .get("enumNames")
                    .and_then(|v| v.as_array())
                    .map(|a| {
                        a.iter()
                            .filter_map(|x| x.as_str().map(str::to_string))
                            .collect()
                    })
                    .unwrap_or_default();
                let active_idx = if let Some(s) = cur.as_str() {
                    enum_names.iter().position(|n| n == s).unwrap_or(0)
                } else {
                    cur.as_i64().unwrap_or(0).max(0) as usize
                };
                if enum_names.is_empty() {
                    div()
                        .text_size(font_xs())
                        .text_color(c(TEXT_MUTED))
                        .child(format!("{label_static}: {cur}"))
                        .into_any_element()
                } else {
                    let cur_lbl = enum_names
                        .get(active_idx)
                        .cloned()
                        .unwrap_or_else(|| enum_names[0].clone());
                    let en_next = enum_names.clone();
                    let is_str = cur.is_string();
                    div()
                        .h(px(22.0))
                        .flex()
                        .items_center()
                        .justify_between()
                        .gap_1()
                        .text_size(font_xs())
                        .child(div().text_color(c(TEXT_MUTED)).child(label_static))
                        .child(
                            div()
                                .flex()
                                .items_center()
                                .gap_1()
                                .child(
                                    div()
                                        .text_color(c(TEXT_SECONDARY))
                                        .truncate()
                                        .child(cur_lbl),
                                )
                                .child(
                                    ui_button(
                                        ElementId::Name(format!("{field_id}-nx").into()),
                                        ">",
                                        ButtonVariant::Secondary,
                                        ButtonSize::Xs,
                                        None,
                                    )
                                    .on_click(move |_, _, cx| {
                                        let ni = (active_idx + 1) % en_next.len();
                                        let val = if is_str {
                                            Value::String(en_next[ni].clone())
                                        } else {
                                            serde_json::json!(ni as i64)
                                        };
                                        emit_field(val, cx);
                                    }),
                                ),
                        )
                        .into_any_element()
                }
            }
            "Asset" => {
                let h = cur.as_u64().unwrap_or(0);
                let filter_str = def
                    .get("assetTypeFilter")
                    .and_then(|v| v.as_str())
                    .unwrap_or("");
                let allowed: &'static [&'static str] = match filter_str.trim() {
                    "Texture" => &["Texture"],
                    "Material" => &["Material", "Material2D"],
                    "StaticMesh" | "Mesh" => &["StaticMesh", "Mesh", "Model"],
                    "SkeletalMesh" => &["SkeletalMesh", "Model"],
                    "Prefab" => &["Prefab"],
                    "Scene" => &["Scene"],
                    "Audio" | "SoundCue" => &["Audio", "SoundCue"],
                    "LuaScript" => &["LuaScript"],
                    "Font" => &["Font"],
                    "Widget" => &["Widget"],
                    "Terrain" => &["Terrain"],
                    _ => &[],
                };
                crate::ui::asset_slot::ui_asset_slot(
                    field_id,
                    label_static,
                    h,
                    allowed,
                    true,
                    engine,
                    overlay,
                    move |new_h, cx| {
                        emit_field(serde_json::json!(new_h), cx);
                    },
                )
            }
            "Entity" => {
                let eid = cur.as_u64().unwrap_or(0);
                entity_picker_row(
                    field_id,
                    label_static,
                    eid,
                    None,
                    hierarchy,
                    move |next_id, cx| {
                        emit_field(serde_json::json!(next_id), cx);
                    },
                )
            }
            _ => div()
                .h(px(20.0))
                .flex()
                .items_center()
                .justify_between()
                .text_size(font_xs())
                .child(div().text_color(c(TEXT_MUTED)).child(label_static))
                .child(
                    div()
                        .text_color(c(TEXT_SECONDARY))
                        .truncate()
                        .child(cur.to_string()),
                )
                .into_any_element(),
        };
        rows.push(row);
    }

    div()
        .pt_1()
        .border_t_1()
        .border_color(c(BORDER))
        .flex()
        .flex_col()
        .gap_1()
        .child(
            div()
                .text_size(font_xs())
                .text_color(c(TEXT_MUTED))
                .child("Script Fields"),
        )
        .children(rows)
        .into_any_element()
}
