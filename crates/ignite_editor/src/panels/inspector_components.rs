#![allow(dead_code)]

//! Component-specific Inspector rendering and editing helpers.

use std::cell::RefCell;
use std::collections::HashMap;
use std::rc::Rc;

use gpui::{AnyElement, App, ElementId, ParentElement, Styled, div, prelude::*, px};
use serde_json::Value;

use crate::engine::{EngineBridge, comp_type_from_str};
use crate::ui::controls::{
    ButtonSize, ButtonVariant, color_swatch, segmented_pill, ui_badge, ui_button, ui_switch,
};
use crate::ui::icons::Icon;
use crate::ui::numeric_input::render_axis_tag;
use crate::ui::overlay::{
    EditorViewKind, OverlayState, notify_editor_views, notify_overlay_views, notify_scene_views,
};
use crate::ui::theme::{
    AXIS_X, AXIS_Y, AXIS_Z, BTN_BG, BTN_HOVER, RADIUS_SM, STATUS_INFO, STATUS_SUCCESS, TEXT,
    TEXT_MUTED, TEXT_SECONDARY, c, font_xs,
};

/// Component type identifiers and labels supported by the Inspector.
pub const ALL_INSPECTABLE_COMPONENTS: &[(&str, &str, i32)] = &[
    ("Rendering", "Rendering", 2),
    ("Widget", "Widget UI", 6),
    ("StaticMesh", "Static Mesh", 12),
    ("SkeletalMesh", "Skeletal Mesh", 11),
    ("IrradianceVolume", "Irradiance Volume", 37),
    ("ReflectionProbe", "Reflection Probe", 38),
    ("Decal", "Decal", 45),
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
pub fn render_extended_component_body(
    engine: &Rc<RefCell<EngineBridge>>,
    overlay: &Rc<RefCell<OverlayState>>,
    ext_cache: &Rc<RefCell<HashMap<(u64, i32), Value>>>,
    uuid: u64,
    comp_type: &str,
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
        "Arrow" => {
            let h = j.get("placeHolder").and_then(|v| v.as_u64()).unwrap_or(0);
            let eng = engine.clone();
            crate::ui::asset_slot::ui_asset_slot(
                format!("{uuid}-arrow-ph"),
                "Placeholder",
                h,
                &[],
                true,
                engine,
                overlay,
                move |new_h, cx| {
                    eng.borrow().component_set_json(
                        uuid,
                        cid,
                        &serde_json::json!({ "placeHolder": new_h }),
                    );
                    notify_editor_views(EditorViewKind::Inspector, cx);
                },
            )
        }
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
            let eng = engine.clone();
            div()
                .flex()
                .flex_col()
                .gap_1()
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
            let eng = engine.clone();
            div()
                .flex()
                .flex_col()
                .gap_1()
                .child(sw("enabled", "Enabled"))
                .child(info_kv(
                    "Connected UUID",
                    format!(
                        "{}",
                        j.get("connectedEntity")
                            .and_then(|v| v.as_u64())
                            .unwrap_or(0)
                    ),
                ))
                .child(enum_row(
                    format!("{uuid}-jtype"),
                    "Type",
                    &["Fixed", "Dist", "Pt", "Hinge", "Slide"],
                    jt.min(4),
                    move |idx, cx| {
                        eng.borrow().component_set_json(
                            uuid,
                            cid,
                            &serde_json::json!({ "type": idx }),
                        );
                        notify_editor_views(EditorViewKind::Inspector, cx);
                    },
                ))
                .child(sw("autoConfigureConnected", "Auto-Configure Anchor"))
                .child(v3("localAnchorA", "Anchor A", 0.1))
                .child(flt("breakForce", "Break Force", 50.0, 0.0, 100000.0))
                .child(sw("enableLimits", "Enable Limits"))
                .child(flt("limitsMin", "Limits Min", 5.0, -180.0, 180.0))
                .child(flt("limitsMax", "Limits Max", 5.0, -180.0, 180.0))
                .child(sw("enableSpring", "Enable Spring"))
                .child(flt("springFrequency", "Spring Freq", 0.5, 0.1, 30.0))
                .into_any_element()
        }
        "Vehicle" => div()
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
            .into_any_element(),
        "Ragdoll" => div()
            .flex()
            .flex_col()
            .gap_1()
            .child(sw("active", "Ragdoll Active"))
            .child(flt("totalMass", "Total Mass", 5.0, 1.0, 500.0))
            .child(flt("blendWeight", "Blend Weight", 0.1, 0.0, 1.0))
            .child(int_r("physicsLayer", "Physics Layer", 1, 0, 31))
            .child(info_kv(
                "Configured Bones",
                format!(
                    "{}",
                    j.get("boneCount").and_then(|v| v.as_u64()).unwrap_or(0)
                ),
            ))
            .into_any_element(),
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
        "Script" => div()
            .flex()
            .flex_col()
            .gap_1()
            .child(info_kv(
                "C# Class",
                j.get("className")
                    .and_then(|v| v.as_str())
                    .unwrap_or("EMPTY")
                    .to_string(),
            ))
            .into_any_element(),
        "LuaScript" => {
            let scr_h = j.get("scriptHandle").and_then(|v| v.as_u64()).unwrap_or(0);
            let eng = engine.clone();
            div()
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
                ))
                .into_any_element()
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
            div()
                .flex()
                .flex_col()
                .gap_1()
                .child(ui_badge(
                    if built {
                        format!("Built ({nodes} nodes)")
                    } else {
                        "Unbuilt".to_string()
                    },
                    Some(if built { STATUS_SUCCESS } else { STATUS_INFO }),
                ))
                .child(sw("drawDebug", "Draw Debug Grid"))
                .child(sw("autoBakeOnStart", "Auto-Bake on Start"))
                .child(flt("cellSize", "Cell Size", 0.1, 0.1, 5.0))
                .child(flt("agentRadius", "Agent Radius", 0.1, 0.1, 5.0))
                .child(flt("agentHeight", "Agent Height", 0.25, 0.5, 10.0))
                .child(flt("maxSlopeDegrees", "Max Slope (deg)", 5.0, 5.0, 85.0))
                .child(flt("maxStepHeight", "Max Step Height", 0.1, 0.05, 5.0))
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
        "BehaviorTree" => div()
            .flex()
            .flex_col()
            .gap_1()
            .child(sw("enabled", "Enabled"))
            .child(info_kv(
                "Tree Name",
                j.get("treeName")
                    .and_then(|v| v.as_str())
                    .unwrap_or("DefaultAI")
                    .to_string(),
            ))
            .child(flt("tickInterval", "Tick Interval", 0.05, 0.0, 10.0))
            .into_any_element(),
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

fn step_f32_row(
    id: String,
    label: &'static str,
    val: f32,
    step: f32,
    min_v: f32,
    max_v: f32,
    on_change: impl Fn(f32, &mut App) + Clone + 'static,
) -> AnyElement {
    div()
        .h(px(22.0))
        .flex()
        .items_center()
        .justify_between()
        .gap_2()
        .text_size(font_xs())
        .child(div().text_color(c(TEXT_MUTED)).child(label))
        .child(crate::ui::drag_number::ui_drag_number(
            id,
            val,
            step,
            min_v,
            max_v,
            "",
            Some(92.0),
            false,
            on_change,
        ))
        .into_any_element()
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
    div()
        .h(px(22.0))
        .flex()
        .items_center()
        .justify_between()
        .gap_2()
        .text_size(font_xs())
        .child(div().text_color(c(TEXT_MUTED)).child(label))
        .child(crate::ui::drag_number::ui_drag_number(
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
        ))
        .into_any_element()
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

fn small_btn(
    id: String,
    lbl: &'static str,
    on_click: impl Fn(&mut App) + 'static,
) -> gpui::Stateful<gpui::Div> {
    div()
        .id(ElementId::Name(id.into()))
        .w(px(16.0))
        .h(px(18.0))
        .rounded(px(RADIUS_SM))
        .bg(c(BTN_BG))
        .hover(|s| s.bg(c(BTN_HOVER)))
        .flex()
        .items_center()
        .justify_center()
        .text_size(font_xs())
        .text_color(c(TEXT))
        .cursor_pointer()
        .on_click(move |_, _, cx| on_click(cx))
        .child(lbl)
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
