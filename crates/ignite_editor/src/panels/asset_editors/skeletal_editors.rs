#![allow(dead_code)]

//! Skeletal animation, skeleton, montage, and skeletal mesh editor views.

use std::cell::RefCell;
use std::collections::{HashMap, HashSet};
use std::rc::Rc;

use gpui::{
    AnyElement, ElementId, InteractiveElement, MouseButton, ParentElement, ScrollHandle, Styled,
    Window, div, prelude::*, px,
};
use serde_json::{Value, json};

use crate::engine::EngineBridge;
use crate::panels::asset_editors::AssetEditorPart;
use crate::panels::asset_editors::helpers::{
    ae_card, ae_float_step_row, ae_int_step_row, ae_kv_row, ae_pill_choice_row, ae_switch_row,
    apply_asset_patch, json_bool, json_f32, json_i64, json_str, json_u64,
};
use crate::panels::asset_editors::preview_3d::{AssetPreviewState, render_asset_preview_3d};
use crate::ui::canvases::anim_timeline::{
    AnimTimelineCallbacks, AnimTimelineState, TimelineBoneTrack, TimelineMarker,
    TimelineMarkerKind, render_anim_timeline,
};
use crate::ui::context_menu::MenuItem;
use crate::ui::controls::{ButtonSize, ButtonVariant, segmented_pill, ui_button};
use crate::ui::icons::{Icon, lucide_icon};
use crate::ui::popover::{PopoverPlacement, TriggerBoundsMap, get_trigger_bounds, ui_combo_box};
use crate::ui::scrollbar::{AxisMode, scroll_area};
use crate::ui::theme::{
    ACCENT_ANIMATION, ACCENT_AUDIO, ACCENT_MATERIAL, ACCENT_PREFAB, ACCENT_SKELETAL_MESH,
    BORDER_SUBTLE, PANEL_BG, RADIUS_SM, SURFACE, TEXT, TEXT_MUTED, TEXT_SECONDARY, c, font_xs,
};

/// Transient selection and timeline state for skeletal asset editors.
pub struct SkeletalUiState {
    pub selected_joint: Option<i64>,
    pub collapsed_joints: HashSet<i64>,
    pub joint_h_scroll: ScrollHandle,
    pub selected_socket: usize,
    pub selected_event: usize,
    pub selected_notify: usize,
    pub body_parts_mask: HashSet<i64>,
    pub montage_tab: usize,
    pub timeline: Rc<RefCell<AnimTimelineState>>,
    pub cached_tracks_handle: u64,
    pub cached_tracks_epoch: u64,
    pub cached_bone_tracks: Vec<TimelineBoneTrack>,
}

impl Default for SkeletalUiState {
    fn default() -> Self {
        Self {
            selected_joint: None,
            collapsed_joints: HashSet::new(),
            joint_h_scroll: ScrollHandle::new(),
            selected_socket: 0,
            selected_event: 0,
            selected_notify: 0,
            body_parts_mask: HashSet::new(),
            montage_tab: 0,
            timeline: Rc::new(RefCell::new(AnimTimelineState::default())),
            cached_tracks_handle: 0,
            cached_tracks_epoch: u64::MAX,
            cached_bone_tracks: Vec::new(),
        }
    }
}

fn parse_vec4_keyframes(v: Option<&Value>) -> Vec<[f32; 4]> {
    v.and_then(|x| x.as_array())
        .map(|arr| {
            arr.iter()
                .filter_map(|item| {
                    let a = item.as_array()?;
                    if a.len() < 4 {
                        return None;
                    }
                    Some([
                        a[0].as_f64()? as f32,
                        a[1].as_f64()? as f32,
                        a[2].as_f64()? as f32,
                        a[3].as_f64()? as f32,
                    ])
                })
                .collect()
        })
        .unwrap_or_default()
}

fn ensure_bone_tracks_cached(
    handle: u64,
    engine: &Rc<RefCell<EngineBridge>>,
    ui_state: &Rc<RefCell<SkeletalUiState>>,
) -> Vec<TimelineBoneTrack> {
    let epoch = engine.borrow().asset_editor_state_epoch();
    {
        let st = ui_state.borrow();
        if st.cached_tracks_handle == handle && st.cached_tracks_epoch == epoch {
            return st.cached_bone_tracks.clone();
        }
    }
    let json = engine.borrow().asset_editor_animation_tracks_json(handle);
    let tracks: Vec<TimelineBoneTrack> = json
        .get("tracks")
        .and_then(|v| v.as_array())
        .map(|arr| {
            arr.iter()
                .map(|t| TimelineBoneTrack {
                    joint_id: json_i64(t, "jointId", -1),
                    parent_id: json_i64(t, "parentId", -1),
                    name: json_str(t, "name", "Joint"),
                    pos_keys: parse_vec4_keyframes(t.get("pos")),
                    rot_keys: parse_vec4_keyframes(t.get("rot")),
                    scale_keys: parse_vec4_keyframes(t.get("scale")),
                })
                .collect()
        })
        .unwrap_or_default();
    let mut st = ui_state.borrow_mut();
    st.cached_tracks_handle = handle;
    st.cached_tracks_epoch = epoch;
    st.cached_bone_tracks = tracks.clone();
    tracks
}

fn json_vec3(v: &Value, key: &str, default: [f32; 3]) -> [f32; 3] {
    v.get(key)
        .and_then(|x| x.as_array())
        .map(|a| {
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
        })
        .unwrap_or(default)
}

// Scrollable skeleton joint hierarchy.
fn render_joint_tree(
    joints: &[Value],
    ui_state: &Rc<RefCell<SkeletalUiState>>,
    highlight_animated: bool,
) -> AnyElement {
    if joints.is_empty() {
        return div()
            .text_size(font_xs())
            .text_color(c(TEXT_MUTED))
            .child("No joints found in skeleton.")
            .into_any_element();
    }

    let mut id_set: HashSet<i64> = HashSet::with_capacity(joints.len());
    for (idx, j) in joints.iter().enumerate() {
        id_set.insert(json_i64(j, "id", idx as i64));
    }

    let mut children_map: HashMap<i64, Vec<usize>> = HashMap::new();
    let mut roots: Vec<usize> = Vec::new();
    for (idx, j) in joints.iter().enumerate() {
        let pid = json_i64(j, "parentId", -1);
        if pid < 0 || !id_set.contains(&pid) {
            roots.push(idx);
        } else {
            children_map.entry(pid).or_default().push(idx);
        }
    }

    let (sel_joint, collapsed_snapshot, h_scroll) = {
        let st = ui_state.borrow();
        (
            st.selected_joint,
            st.collapsed_joints.clone(),
            st.joint_h_scroll.clone(),
        )
    };

    struct FlatJointRow<'a> {
        jid: i64,
        parent_id: i64,
        name: String,
        animated: bool,
        depth: usize,
        has_children: bool,
        is_collapsed: bool,
        _phantom: std::marker::PhantomData<&'a ()>,
    }

    fn walk<'a>(
        idx: usize,
        depth: usize,
        joints: &'a [Value],
        children_map: &HashMap<i64, Vec<usize>>,
        collapsed: &HashSet<i64>,
        visited: &mut HashSet<i64>,
        out: &mut Vec<FlatJointRow<'a>>,
    ) {
        let j = &joints[idx];
        let jid = json_i64(j, "id", idx as i64);
        if !visited.insert(jid) {
            return;
        }
        let kids = children_map.get(&jid);
        let has_children = kids.is_some_and(|v| !v.is_empty());
        let is_collapsed = collapsed.contains(&jid);
        out.push(FlatJointRow {
            jid,
            parent_id: json_i64(j, "parentId", -1),
            name: json_str(j, "name", "Bone"),
            animated: json_bool(j, "animated", false),
            depth,
            has_children,
            is_collapsed,
            _phantom: std::marker::PhantomData,
        });
        if has_children && !is_collapsed {
            if let Some(child_indices) = kids {
                for &cidx in child_indices {
                    walk(
                        cidx,
                        depth + 1,
                        joints,
                        children_map,
                        collapsed,
                        visited,
                        out,
                    );
                }
            }
        }
    }

    let mut visited = HashSet::with_capacity(joints.len());
    let mut flat: Vec<FlatJointRow> = Vec::with_capacity(joints.len());
    for root_idx in roots {
        walk(
            root_idx,
            0,
            joints,
            &children_map,
            &collapsed_snapshot,
            &mut visited,
            &mut flat,
        );
    }

    let mut max_name_chars = 8usize;
    let mut max_depth = 0usize;
    for r in &flat {
        max_name_chars = max_name_chars.max(r.name.chars().count());
        max_depth = max_depth.max(r.depth);
    }
    let content_min_w = (max_name_chars as f32 * 7.2 + max_depth as f32 * 14.0 + 132.0).max(240.0);
    let tree_h = (flat.len() as f32 * 24.0 + 14.0).clamp(64.0, 340.0);

    let mut rows = div().min_w(px(content_min_w)).flex().flex_col().gap_0p5();
    for r in flat {
        let jid = r.jid;
        let parent_id = r.parent_id;
        let active = sel_joint == Some(jid);
        let st_pick = ui_state.clone();
        let st_toggle = ui_state.clone();

        rows = rows.child(
            div()
                .id(ElementId::Name(format!("skel-j-{jid}").into()))
                .h(px(22.0))
                .w_full()
                .pl(px(4.0 + r.depth as f32 * 14.0))
                .pr_2()
                .rounded(px(RADIUS_SM))
                .bg(c(if active { SURFACE } else { PANEL_BG }))
                .border_1()
                .border_color(c(if active { ACCENT_PREFAB } else { BORDER_SUBTLE }))
                .flex()
                .items_center()
                .justify_between()
                .gap_2()
                .cursor_pointer()
                .on_click(move |_, _, cx| {
                    st_pick.borrow_mut().selected_joint = Some(jid);
                    cx.refresh_windows();
                })
                .child(
                    div()
                        .flex()
                        .items_center()
                        .gap_1()
                        .child(if r.has_children {
                            div()
                                .id(ElementId::Name(format!("skel-j-exp-{jid}").into()))
                                .w(px(14.0))
                                .h(px(14.0))
                                .flex()
                                .items_center()
                                .justify_center()
                                .rounded(px(3.0))
                                .on_mouse_down(MouseButton::Left, |_, _, cx| cx.stop_propagation())
                                .on_click(move |_, _, cx| {
                                    cx.stop_propagation();
                                    let mut st = st_toggle.borrow_mut();
                                    if !st.collapsed_joints.remove(&jid) {
                                        st.collapsed_joints.insert(jid);
                                    }
                                    cx.refresh_windows();
                                })
                                .child(lucide_icon(
                                    if r.is_collapsed {
                                        Icon::ChevronRight
                                    } else {
                                        Icon::ChevronDown
                                    },
                                    11.0,
                                    TEXT_MUTED,
                                ))
                                .into_any_element()
                        } else {
                            div().w(px(14.0)).h(px(14.0)).into_any_element()
                        })
                        .child(
                            div()
                                .w(px(6.0))
                                .h(px(6.0))
                                .flex_shrink_0()
                                .rounded(px(99.0))
                                .bg(c(if highlight_animated && r.animated {
                                    0x22c55e
                                } else {
                                    TEXT_MUTED
                                })),
                        )
                        .child(
                            div()
                                .text_size(font_xs())
                                .whitespace_nowrap()
                                .text_color(c(if highlight_animated && r.animated {
                                    0x86efac
                                } else if active {
                                    TEXT
                                } else {
                                    TEXT_SECONDARY
                                }))
                                .child(r.name),
                        ),
                )
                .child(
                    div()
                        .text_size(font_xs())
                        .whitespace_nowrap()
                        .flex_shrink_0()
                        .text_color(c(TEXT_MUTED))
                        .child(format!("#{jid} (p:{parent_id})")),
                ),
        );
    }

    div()
        .w_full()
        .h(px(tree_h))
        .child(scroll_area(
            "skel-bones-hscroll",
            &h_scroll,
            AxisMode::Both,
            rows,
        ))
        .into_any_element()
}

/// Renders skeletal mesh metadata, LOD preview controls, and associated mesh settings.
// Skeletal mesh preview, LOD inspection/generation, and material properties.
pub fn render_skeletal_mesh_editor(
    handle: u64,
    data: &Value,
    engine: &Rc<RefCell<EngineBridge>>,
    overlay: &Rc<RefCell<crate::ui::overlay::OverlayState>>,
    preview_state: &Rc<RefCell<AssetPreviewState>>,
    ui_state: &Rc<RefCell<SkeletalUiState>>,
    scroll_handle: &ScrollHandle,
    trigger_bounds: &TriggerBoundsMap,
    window: &Window,
    part: AssetEditorPart,
) -> AnyElement {
    let skel_h = json_u64(data, "skeletonHandle", 0);
    let anim_h = json_u64(data, "animatorHandle", 0);
    let lod_cnt = json_u64(data, "lodCount", 1);
    let verts = json_u64(data, "totalVertices", 0);
    let tris = json_u64(data, "totalTriangles", 0);
    let wireframe = json_bool(data, "wireframe", false);
    let anim_playing = json_bool(data, "animPlaying", false);
    let forced_lod = json_i64(data, "forcedLod", -1);

    let last_lod = json_u64(data, "lastPreviewLod", 0);
    let last_screen = json_f32(data, "lastPreviewScreenSize", 1.0);
    let last_tris = json_u64(data, "lastPreviewTris", tris);
    let last_verts = json_u64(data, "lastPreviewVerts", verts);

    let lod_settings = data.get("lodSettings").cloned().unwrap_or_default();
    let auto_gen = json_bool(&lod_settings, "autoGenerate", true);
    let target_lods = json_i64(&lod_settings, "lodCount", 4);
    let lod_bias = json_f32(&lod_settings, "lodBias", 0.0);

    let lod_rows = data
        .get("lods")
        .and_then(|v| v.as_array())
        .cloned()
        .unwrap_or_default();
    let submeshes = data
        .get("submeshes")
        .and_then(|v| v.as_array())
        .cloned()
        .unwrap_or_default();
    let joints: Vec<Value> = data
        .get("joints")
        .and_then(|v| v.as_array())
        .cloned()
        .unwrap_or_default();

    let e_wf = engine.clone();
    let e_lod = engine.clone();
    let ov_lod = overlay.clone();
    let tb_lod = trigger_bounds.clone();
    let e_gen = engine.clone();
    let e_clr = engine.clone();

    let lod_label = if forced_lod < 0 {
        "Forced LOD: Auto".to_string()
    } else {
        format!("Forced LOD: {forced_lod}")
    };

    // Preview pane with Forced LOD selector and Wireframe toggle (matching Static Mesh editor).
    let preview = div()
        .size_full()
        .p_2()
        .flex()
        .flex_col()
        .gap_2()
        .child(
            div()
                .flex()
                .items_center()
                .justify_between()
                .gap_1p5()
                .child(
                    ui_combo_box(
                        "skm-forced-lod",
                        lod_label,
                        Some(Icon::Layers),
                        false,
                        None,
                        format!("skm-lod-{handle}"),
                        tb_lod.clone(),
                    )
                    .on_click(move |ev: &gpui::ClickEvent, _, cx| {
                        let bounds = get_trigger_bounds(
                            &tb_lod,
                            &format!("skm-lod-{handle}"),
                            ev.position(),
                        );
                        let mut items = vec![{
                            let eng = e_lod.clone();
                            MenuItem::toggle("Auto", forced_lod < 0, move |_, cx| {
                                apply_asset_patch(&eng, handle, json!({ "forcedLod": -1 }), cx);
                            })
                        }];
                        for idx in 0..(lod_cnt.min(6) as i64) {
                            let eng = e_lod.clone();
                            items.push(MenuItem::toggle(
                                format!("LOD {idx}"),
                                forced_lod == idx,
                                move |_, cx| {
                                    apply_asset_patch(
                                        &eng,
                                        handle,
                                        json!({ "forcedLod": idx }),
                                        cx,
                                    );
                                },
                            ));
                        }
                        ov_lod.borrow_mut().open_anchored_menu(
                            bounds,
                            PopoverPlacement::BottomStart,
                            items,
                        );
                        cx.refresh_windows();
                    }),
                )
                .child(
                    div()
                        .flex()
                        .items_center()
                        .gap_1p5()
                        .when(anim_h != 0, |d| {
                            let e_ap = engine.clone();
                            d.child(
                                segmented_pill(
                                    "skm-anim-preview-pill",
                                    if anim_playing { "Anim Preview: On" } else { "Anim Preview: Off" },
                                    Some(if anim_playing { Icon::Pause } else { Icon::Play }),
                                    anim_playing,
                                )
                                .on_click(move |_, _, cx| {
                                    apply_asset_patch(
                                        &e_ap,
                                        handle,
                                        json!({ "animPlaying": !anim_playing }),
                                        cx,
                                    );
                                }),
                            )
                        })
                        .child(
                            segmented_pill("skm-wf-pill", "Wireframe", Some(Icon::Grid2x2), wireframe)
                                .on_click(move |_, _, cx| {
                                    apply_asset_patch(
                                        &e_wf,
                                        handle,
                                        json!({ "wireframe": !wireframe }),
                                        cx,
                                    );
                                }),
                        ),
                ),
        )
        .child(div().flex_1().min_h_0().child(render_asset_preview_3d(
            "smesh-prev",
            handle,
            engine,
            preview_state,
            window,
        )));

    let right = div().size_full().bg(c(PANEL_BG)).child(scroll_area(
        "skm-scroll",
        scroll_handle,
        AxisMode::Both,
        crate::ui::panel_layout::asset_property_stack()
            // Summary of the mesh, live LOD metrics, and its associated skeleton.
            .child(ae_card(
                "skm-summary",
                "Skeletal Mesh & Live LOD Metrics",
                Icon::Package,
                ACCENT_SKELETAL_MESH,
                div()
                    .flex()
                    .flex_col()
                    .gap_1p5()
                    .child(crate::ui::asset_slot::ui_asset_slot(
                        format!("skm-{handle}-skel"),
                        "Skeleton",
                        skel_h,
                        &["Skeleton"],
                        true,
                        engine,
                        overlay,
                        {
                            let eng = engine.clone();
                            move |new_h, cx| {
                                apply_asset_patch(
                                    &eng,
                                    handle,
                                    json!({ "skeletonHandle": new_h }),
                                    cx,
                                )
                            }
                        },
                    ))
                    .child(crate::ui::asset_slot::ui_asset_slot(
                        format!("skm-{handle}-anim"),
                        "Animator",
                        anim_h,
                        &["AnimatorController", "LocomotionController"],
                        true,
                        engine,
                        overlay,
                        {
                            let eng = engine.clone();
                            move |new_h, cx| {
                                apply_asset_patch(
                                    &eng,
                                    handle,
                                    json!({ "animatorHandle": new_h }),
                                    cx,
                                )
                            }
                        },
                    ))
                    .child(ae_kv_row("Total Vertices", format!("{verts}")))
                    .child(ae_kv_row("Base Triangles", format!("{tris}")))
                    .child(ae_kv_row("LOD Levels", format!("{lod_cnt}")))
                    .child(ae_kv_row(
                        "Active Preview LOD",
                        format!("LOD {last_lod} (screen {last_screen:.2}, {last_tris} tris / {last_verts} verts)"),
                    ))
                    .into_any_element(),
            ))
            // Settings used when generating skeletal mesh levels of detail.
            .child(ae_card(
                "skm-lod-cfg",
                "LOD Generation (meshoptimizer)",
                Icon::Layers,
                ACCENT_SKELETAL_MESH,
                div()
                    .flex()
                    .flex_col()
                    .gap_1p5()
                    .child(ae_switch_row(
                        "skm-auto-lod",
                        "Auto Generate LODs",
                        auto_gen,
                        {
                            let eng = engine.clone();
                            let mut next = lod_settings.clone();
                            next["autoGenerate"] = json!(!auto_gen);
                            move |_, cx| {
                                apply_asset_patch(&eng, handle, json!({ "lodSettings": next }), cx)
                            }
                        },
                    ))
                    .child(ae_int_step_row(
                        "skm-lod-cnt",
                        "Target LOD Count",
                        target_lods,
                        1,
                        1,
                        6,
                        {
                            let eng = engine.clone();
                            let base = lod_settings.clone();
                            Rc::new(move |val, cx| {
                                let mut next = base.clone();
                                next["lodCount"] = json!(val);
                                apply_asset_patch(&eng, handle, json!({ "lodSettings": next }), cx);
                            })
                        },
                    ))
                    .child(ae_float_step_row(
                        "skm-lod-bias",
                        "LOD Bias",
                        lod_bias,
                        0.25,
                        -2.0,
                        2.0,
                        "",
                        {
                            let eng = engine.clone();
                            let base = lod_settings.clone();
                            Rc::new(move |val, cx| {
                                let mut next = base.clone();
                                next["lodBias"] = json!(val);
                                apply_asset_patch(&eng, handle, json!({ "lodSettings": next }), cx);
                            })
                        },
                    ))
                    .child(
                        div()
                            .flex()
                            .items_center()
                            .gap_1p5()
                            .child(
                                ui_button(
                                    "skm-gen-lods",
                                    "Generate LODs",
                                    ButtonVariant::Primary,
                                    ButtonSize::Xs,
                                    Some(Icon::Sparkles),
                                )
                                .on_click(move |_, _, cx| {
                                    e_gen.borrow().asset_editor_action(
                                        handle,
                                        "generate_lods",
                                        &json!({}),
                                    );
                                    cx.refresh_windows();
                                }),
                            )
                            .child(
                                ui_button(
                                    "skm-clr-lods",
                                    "Clear LODs",
                                    ButtonVariant::Secondary,
                                    ButtonSize::Xs,
                                    Some(Icon::Trash2),
                                )
                                .on_click(move |_, _, cx| {
                                    e_clr.borrow().asset_editor_action(
                                        handle,
                                        "clear_lods",
                                        &json!({}),
                                    );
                                    cx.refresh_windows();
                                }),
                            ),
                    )
                    .into_any_element(),
            ))
            // Per-level mesh detail information.
            .child(ae_card(
                "skm-lod-tbl",
                "LOD Table",
                Icon::Grid2x2,
                ACCENT_SKELETAL_MESH,
                div()
                    .flex()
                    .flex_col()
                    .gap_1()
                    .children(lod_rows.iter().enumerate().map(|(i, row)| {
                        let l = json_u64(row, "lod", i as u64);
                        let ss = json_f32(row, "screenSize", 1.0);
                        let ratio = json_f32(row, "targetRatio", 1.0);
                        let l_tris = json_u64(row, "triangles", 0);
                        let l_verts = json_u64(row, "vertices", 0);
                        div()
                            .h(px(22.0))
                            .px_1p5()
                            .rounded(px(4.0))
                            .bg(c(SURFACE))
                            .flex()
                            .items_center()
                            .justify_between()
                            .text_size(font_xs())
                            .child(
                                div()
                                    .text_color(c(TEXT_SECONDARY))
                                    .child(format!("LOD {l}")),
                            )
                            .child(
                                div()
                                    .text_color(c(TEXT_SECONDARY))
                                    .child(format!("Scr {ss:.2}")),
                            )
                            .child(
                                div()
                                    .text_color(c(TEXT_SECONDARY))
                                    .child(format!("{}%", (ratio * 100.0).round())),
                            )
                            .child(
                                div()
                                    .text_color(c(TEXT_MUTED))
                                    .child(format!("{l_tris} tris / {l_verts} v")),
                            )
                    }))
                    .into_any_element(),
            ))
            // Material assignments for individual submeshes.
            .child(ae_card(
                "skm-submeshes",
                "Submesh Material Slots",
                Icon::Sparkles,
                ACCENT_MATERIAL,
                div()
                    .flex()
                    .flex_col()
                    .gap_1()
                    .children(submeshes.iter().map(|s| {
                        let idx = json_u64(s, "index", 0);
                        let name = s.get("name").and_then(|v| v.as_str()).unwrap_or("Submesh");
                        let mat_h = json_u64(s, "materialHandle", 0);
                        let eng_m = engine.clone();
                        crate::ui::asset_slot::ui_asset_slot(
                            format!("skm-{handle}-submat-{idx}"),
                            format!("[{idx}] {name}"),
                            mat_h,
                            &["Material"],
                            true,
                            engine,
                            overlay,
                            move |new_h, cx| {
                                apply_asset_patch(
                                    &eng_m,
                                    handle,
                                    json!({ "submeshMaterials": [{ "index": idx, "materialHandle": new_h }] }),
                                    cx,
                                );
                            },
                        )
                    }))
                    .into_any_element(),
            ))
            // Joint structure used by the skeletal mesh.
            .child(ae_card(
                "skm-joints",
                "Rig Hierarchy",
                Icon::Layers,
                ACCENT_ANIMATION,
                render_joint_tree(&joints, ui_state, false),
            )),
    ));

    match part {
        AssetEditorPart::Canvas => preview.into_any_element(),
        AssetEditorPart::Inspector => right.into_any_element(),
    }
}

/// Renders the bone hierarchy and skeleton asset controls.
// Skeleton preview and joint hierarchy.
pub fn render_skeleton_editor(
    handle: u64,
    data: &Value,
    engine: &Rc<RefCell<EngineBridge>>,
    overlay: &Rc<RefCell<crate::ui::overlay::OverlayState>>,
    preview_state: &Rc<RefCell<AssetPreviewState>>,
    ui_state: &Rc<RefCell<SkeletalUiState>>,
    scroll_handle: &ScrollHandle,
    window: &Window,
    part: AssetEditorPart,
) -> AnyElement {
    let _ = overlay;
    let joints: Vec<Value> = data
        .get("joints")
        .and_then(|v| v.as_array())
        .cloned()
        .unwrap_or_default();
    let sockets: Vec<Value> = data
        .get("sockets")
        .and_then(|v| v.as_array())
        .cloned()
        .unwrap_or_default();

    let sel_sock = {
        let mut st = ui_state.borrow_mut();
        if !sockets.is_empty() && st.selected_socket >= sockets.len() {
            st.selected_socket = 0;
        }
        st.selected_socket
    };

    let mut socket_rows = div().flex().flex_col().gap_1();
    for (idx, sock) in sockets.iter().enumerate() {
        let sname = json_str(sock, "name", "Socket");
        let jid = json_i64(sock, "parentJointId", -1);
        let active = idx == sel_sock;
        let st_pick = ui_state.clone();
        let eng_del = engine.clone();
        let socks_del = sockets.clone();
        socket_rows = socket_rows.child(
            div()
                .id(ElementId::Name(format!("skel-sock-{idx}").into()))
                .h(px(24.0))
                .px_2()
                .rounded(px(RADIUS_SM))
                .bg(c(if active { SURFACE } else { PANEL_BG }))
                .border_1()
                .border_color(c(if active { ACCENT_PREFAB } else { BORDER_SUBTLE }))
                .flex()
                .items_center()
                .justify_between()
                .cursor_pointer()
                .on_click(move |_, _, cx| {
                    st_pick.borrow_mut().selected_socket = idx;
                    cx.refresh_windows();
                })
                .child(
                    div()
                        .text_size(font_xs())
                        .text_color(c(TEXT))
                        .child(format!("{sname} (joint #{jid})")),
                )
                .child(
                    div()
                        .id(ElementId::Name(format!("skel-sock-del-{idx}").into()))
                        .cursor_pointer()
                        .on_mouse_down(MouseButton::Left, |_, _, cx| cx.stop_propagation())
                        .on_click(move |_, _, cx| {
                            let mut next = socks_del.clone();
                            if idx < next.len() {
                                next.remove(idx);
                                apply_asset_patch(&eng_del, handle, json!({ "sockets": next }), cx);
                            }
                        })
                        .child(lucide_icon(Icon::Trash2, 11.0, TEXT_MUTED)),
                ),
        );
    }

    let sock_editor = if let Some(sock) = sockets.get(sel_sock) {
        let pos = json_vec3(sock, "position", [0.0, 0.0, 0.0]);
        let rot = json_vec3(sock, "rotation", [0.0, 0.0, 0.0]);
        let parent_id = json_i64(sock, "parentJointId", 0);
        let mut col = div().flex().flex_col().gap_1();
        col = col.child(ae_int_step_row(
            "sk-pj",
            "Parent Joint ID",
            parent_id,
            1,
            -1,
            (joints.len() as i64).saturating_sub(1).max(0),
            {
                let eng = engine.clone();
                let socks_c = sockets.clone();
                Rc::new(move |v, cx| {
                    let mut next = socks_c.clone();
                    if let Some(obj) = next.get_mut(sel_sock).and_then(|x| x.as_object_mut()) {
                        obj.insert("parentJointId".to_string(), json!(v));
                        apply_asset_patch(&eng, handle, json!({ "sockets": next }), cx);
                    }
                })
            },
        ));
        for (axis_i, (lbl, id)) in [("Pos X", "sk-px"), ("Pos Y", "sk-py"), ("Pos Z", "sk-pz")]
            .into_iter()
            .enumerate()
        {
            let eng = engine.clone();
            let socks_c = sockets.clone();
            col = col.child(ae_float_step_row(
                id,
                lbl,
                pos[axis_i],
                0.05,
                -100.0,
                100.0,
                "m",
                Rc::new(move |v, cx| {
                    let mut next = socks_c.clone();
                    if let Some(obj) = next.get_mut(sel_sock).and_then(|x| x.as_object_mut()) {
                        let mut p = pos;
                        p[axis_i] = v;
                        obj.insert("position".to_string(), json!(p));
                        apply_asset_patch(&eng, handle, json!({ "sockets": next }), cx);
                    }
                }),
            ));
        }
        for (axis_i, (lbl, id)) in [("Rot X", "sk-rx"), ("Rot Y", "sk-ry"), ("Rot Z", "sk-rz")]
            .into_iter()
            .enumerate()
        {
            let eng = engine.clone();
            let socks_c = sockets.clone();
            col = col.child(ae_float_step_row(
                id,
                lbl,
                rot[axis_i],
                5.0,
                -360.0,
                360.0,
                "deg",
                Rc::new(move |v, cx| {
                    let mut next = socks_c.clone();
                    if let Some(obj) = next.get_mut(sel_sock).and_then(|x| x.as_object_mut()) {
                        let mut r = rot;
                        r[axis_i] = v;
                        obj.insert("rotation".to_string(), json!(r));
                        apply_asset_patch(&eng, handle, json!({ "sockets": next }), cx);
                    }
                }),
            ));
        }
        col.into_any_element()
    } else {
        div()
            .text_size(font_xs())
            .text_color(c(TEXT_MUTED))
            .child("Select or add a socket to edit transform.")
            .into_any_element()
    };

    let eng_add = engine.clone();
    let socks_add = sockets.clone();
    let sel_j_default = ui_state.borrow().selected_joint.unwrap_or(0).max(0);

    // Preview pane for the skeletal asset.
    let preview = div()
        .flex_1()
        .min_w_0()
        .h_full()
        .p_2()
        .child(render_asset_preview_3d(
            "skel-prev",
            handle,
            engine,
            preview_state,
            window,
        ));

    let right = div().size_full().bg(c(PANEL_BG)).child(scroll_area(
        "skel-scroll",
        scroll_handle,
        AxisMode::Both,
        crate::ui::panel_layout::asset_property_stack()
            // Bone hierarchy for the skeleton asset.
            .child(ae_card(
                "skel-bones",
                "Skeleton Hierarchy",
                Icon::Layers,
                ACCENT_ANIMATION,
                render_joint_tree(&joints, ui_state, false),
            ))
            // Named attachment points on the skeleton.
            .child(ae_card(
                "skel-sockets",
                "Sockets",
                Icon::Crosshair,
                ACCENT_PREFAB,
                div()
                    .flex()
                    .flex_col()
                    .gap_1p5()
                    .child(
                        ui_button(
                            "skel-add-sock",
                            "+ Add Socket",
                            ButtonVariant::Primary,
                            ButtonSize::Xs,
                            None,
                        )
                        .on_click(move |_, _, cx| {
                            let mut next = socks_add.clone();
                            let idx = next.len();
                            next.push(json!({
                                "name": format!("Socket_{idx}"),
                                "parentJointId": sel_j_default,
                                "position": [0.0, 0.0, 0.0],
                                "rotation": [0.0, 0.0, 0.0],
                                "scale": [1.0, 1.0, 1.0],
                            }));
                            apply_asset_patch(&eng_add, handle, json!({ "sockets": next }), cx);
                        }),
                    )
                    .child(socket_rows)
                    .child(sock_editor)
                    .into_any_element(),
            )),
    ));

    match part {
        AssetEditorPart::Canvas => preview.into_any_element(),
        AssetEditorPart::Inspector => right.into_any_element(),
    }
}

/// Renders the skeletal animation clip and its timeline controls.
// Animation preview, playback and timeline properties.
pub fn render_skeletal_animation_editor(
    handle: u64,
    data: &Value,
    engine: &Rc<RefCell<EngineBridge>>,
    overlay: &Rc<RefCell<crate::ui::overlay::OverlayState>>,
    preview_state: &Rc<RefCell<AssetPreviewState>>,
    ui_state: &Rc<RefCell<SkeletalUiState>>,
    scroll_handle: &ScrollHandle,
    window: &Window,
    part: AssetEditorPart,
) -> AnyElement {
    let duration = json_f32(data, "duration", 1.0).max(0.05);
    let tps = json_f32(data, "ticksPerSeconds", 30.0);
    let root_motion = json_bool(data, "rootMotion", false);
    let in_place = json_bool(data, "inPlace", false);
    let anim_time = json_f32(data, "animTime", 0.0);
    let joints: Vec<Value> = data
        .get("joints")
        .and_then(|v| v.as_array())
        .cloned()
        .unwrap_or_default();
    let events: Vec<Value> = data
        .get("events")
        .and_then(|v| v.as_array())
        .cloned()
        .unwrap_or_default();

    let sel_ev = {
        let mut st = ui_state.borrow_mut();
        if !events.is_empty() && st.selected_event >= events.len() {
            st.selected_event = 0;
        }
        st.selected_event
    };

    let eng_add_ev = engine.clone();
    let events_add = events.clone();

    let preview_mesh_h = json_u64(data, "previewSkeletalMeshHandle", 0);
    let drag_accepts_skmesh = overlay
        .borrow()
        .drag_ghost
        .as_ref()
        .and_then(|g| g.asset_path.as_deref())
        .is_some_and(|p| {
            crate::ui::asset_slot::drag_matches_types(p, &["SkeletalMesh"], engine).is_some()
        });
    let eng_drop = engine.clone();
    let ov_drop = overlay.clone();

    let left_col = div().flex_1().min_w_0().h_full().flex().flex_col().child(
        div()
            .id(ElementId::Name(format!("ska-drop-{handle}").into()))
            .relative()
            .flex_1()
            .min_h_0()
            .p_2()
            .when(drag_accepts_skmesh, |d| {
                d.child(
                    div()
                        .absolute()
                        .inset_2()
                        .rounded(px(RADIUS_SM))
                        .border_2()
                        .border_dashed()
                        .border_color(c(ACCENT_SKELETAL_MESH)),
                )
            })
            .on_mouse_up(MouseButton::Left, move |_, _, cx| {
                let path = ov_drop
                    .borrow()
                    .drag_ghost
                    .as_ref()
                    .and_then(|g| g.asset_path.clone());
                if let Some(p) = path {
                    if let Some(new_h) = crate::ui::asset_slot::drag_matches_types(
                        &p,
                        &["SkeletalMesh"],
                        &eng_drop,
                    ) {
                        ov_drop.borrow_mut().drag_ghost = None;
                        cx.stop_propagation();
                        apply_asset_patch(
                            &eng_drop,
                            handle,
                            json!({ "previewSkeletalMeshHandle": new_h }),
                            cx,
                        );
                        crate::ui::overlay::notify_asset_drag_targets(cx);
                    }
                }
            })
            .child(render_asset_preview_3d(
                "ska-prev",
                handle,
                engine,
                preview_state,
                window,
            ))
            .when(preview_mesh_h == 0 || drag_accepts_skmesh, |d| {
                d.child(
                    div()
                        .absolute()
                        .bottom_4()
                        .left_4()
                        .px_2p5()
                        .py_1()
                        .rounded(px(RADIUS_SM))
                        .bg(crate::ui::theme::c_alpha(PANEL_BG, 0xDC))
                        .border_1()
                        .border_color(c(if drag_accepts_skmesh {
                            ACCENT_SKELETAL_MESH
                        } else {
                            BORDER_SUBTLE
                        }))
                        .text_size(font_xs())
                        .text_color(c(TEXT_SECONDARY))
                        .child(if drag_accepts_skmesh {
                            "Drop Skeletal Mesh (.skmesh) to Preview"
                        } else {
                            "Drag & drop a Skeletal Mesh (.skmesh) here or assign Preview Mesh in Inspector"
                        }),
                )
            }),
    );

    // Animation event entries.
    let mut ev_list = div().flex().flex_col().gap_1();
    for (idx, ev) in events.iter().enumerate() {
        let ename = json_str(ev, "name", "Event");
        let etime_sec = json_f32(ev, "time", 0.0).clamp(0.0, 1.0) * duration;
        let st_p = ui_state.clone();
        let eng_del = engine.clone();
        let ev_del = events.clone();
        ev_list = ev_list.child(
            div()
                .id(ElementId::Name(format!("ska-ev-{idx}").into()))
                .h(px(24.0))
                .px_2()
                .rounded(px(RADIUS_SM))
                .bg(c(if idx == sel_ev { SURFACE } else { PANEL_BG }))
                .border_1()
                .border_color(c(if idx == sel_ev {
                    ACCENT_PREFAB
                } else {
                    BORDER_SUBTLE
                }))
                .flex()
                .items_center()
                .justify_between()
                .cursor_pointer()
                .on_click(move |_, _, cx| {
                    st_p.borrow_mut().selected_event = idx;
                    cx.refresh_windows();
                })
                .child(
                    div()
                        .text_size(font_xs())
                        .text_color(c(TEXT))
                        .child(format!("{ename} @ {etime_sec:.2}s")),
                )
                .child(
                    div()
                        .id(ElementId::Name(format!("ska-ev-del-{idx}").into()))
                        .cursor_pointer()
                        .on_mouse_down(MouseButton::Left, |_, _, cx| cx.stop_propagation())
                        .on_click(move |_, _, cx| {
                            let mut next = ev_del.clone();
                            if idx < next.len() {
                                next.remove(idx);
                                apply_asset_patch(&eng_del, handle, json!({ "events": next }), cx);
                            }
                        })
                        .child(lucide_icon(Icon::Trash2, 11.0, TEXT_MUTED)),
                ),
        );
    }

    let right_col = div().size_full().bg(c(PANEL_BG)).child(scroll_area(
        "ska-scroll",
        scroll_handle,
        AxisMode::Both,
        crate::ui::panel_layout::asset_property_stack()
            // Clip timing and playback properties.
            .child(ae_card(
                "ska-props",
                "Skeletal Animation",
                Icon::Film,
                ACCENT_ANIMATION,
                div()
                    .flex()
                    .flex_col()
                    .gap_1p5()
                    .child(ae_kv_row("Duration", format!("{duration:.3} s")))
                    .child(ae_kv_row("Ticks / Sec", format!("{tps:.1}")))
                    .child(crate::ui::asset_slot::ui_asset_slot(
                        format!("ska-{handle}-prev-mesh"),
                        "Preview Mesh",
                        preview_mesh_h,
                        &["SkeletalMesh"],
                        true,
                        engine,
                        overlay,
                        {
                            let eng = engine.clone();
                            move |new_h, cx| {
                                apply_asset_patch(
                                    &eng,
                                    handle,
                                    json!({ "previewSkeletalMeshHandle": new_h }),
                                    cx,
                                );
                            }
                        },
                    ))
                    .child(ae_switch_row("ska-rm", "Root Motion", root_motion, {
                        let eng = engine.clone();
                        move |_, cx| {
                            apply_asset_patch(
                                &eng,
                                handle,
                                json!({ "rootMotion": !root_motion }),
                                cx,
                            )
                        }
                    }))
                    .child(ae_switch_row("ska-ip", "In Place", in_place, {
                        let eng = engine.clone();
                        move |_, cx| {
                            apply_asset_patch(&eng, handle, json!({ "inPlace": !in_place }), cx)
                        }
                    }))
                    .into_any_element(),
            ))
            // Events associated with positions in the animation.
            .child(ae_card(
                "ska-events",
                "Animation Events",
                Icon::Volume2,
                ACCENT_AUDIO,
                div()
                    .flex()
                    .flex_col()
                    .gap_1p5()
                    .child(
                        ui_button(
                            "ska-add-ev",
                            "+ Add Event @ Playhead",
                            ButtonVariant::Primary,
                            ButtonSize::Xs,
                            None,
                        )
                        .on_click(move |_, _, cx| {
                            let mut next = events_add.clone();
                            let norm_t = (anim_time / duration).clamp(0.0, 1.0);
                            next.push(json!({
                                "time": norm_t,
                                "name": format!("Event_{}", next.len()),
                                "action": 1,
                                "audioHandle": 0,
                            }));
                            apply_asset_patch(&eng_add_ev, handle, json!({ "events": next }), cx);
                        }),
                    )
                    .child(ev_list)
                    .when(sel_ev < events.len(), |d| {
                        let audio_h = json_u64(&events[sel_ev], "audioHandle", 0);
                        let ev_action = json_i64(&events[sel_ev], "action", 0);
                        let ev_name = json_str(&events[sel_ev], "name", "Event");
                        let ev_sock = json_str(&events[sel_ev], "socketOrBoneName", "");
                        let ev_vol = json_f32(&events[sel_ev], "volumeMultiplier", 1.0);
                        let ev_pvar = json_f32(&events[sel_ev], "pitchVariance", 0.0);
                        let ev_surf = json_bool(&events[sel_ev], "surfaceLookup", false);
                        let eng_act = engine.clone();
                        let ev_act = events.clone();
                        let eng_au = engine.clone();
                        let ev_au = events.clone();
                        d.child(ae_kv_row("Event Name", ev_name))
                            .when(ev_action == 0, |d| {
                                d.child(ae_kv_row(
                                    "Bone/Audio",
                                    format!(
                                        "{} | vol {:.2} | pVar {:.2} | surf {}",
                                        if ev_sock.is_empty() { "root" } else { ev_sock.as_str() },
                                        ev_vol,
                                        ev_pvar,
                                        if ev_surf { "on" } else { "off" }
                                    ),
                                ))
                            })
                            .child(ae_pill_choice_row(
                                "ska-ev-action",
                                "Action",
                                &[("Audio", 0), ("Script", 1)],
                                ev_action,
                                move |v, cx| {
                                    let mut next = ev_act.clone();
                                    if let Some(obj) =
                                        next.get_mut(sel_ev).and_then(|x| x.as_object_mut())
                                    {
                                        obj.insert("action".to_string(), json!(v));
                                        apply_asset_patch(
                                            &eng_act,
                                            handle,
                                            json!({ "events": next }),
                                            cx,
                                        );
                                    }
                                },
                            ))
                            .child(crate::ui::asset_slot::ui_asset_slot(
                                format!("ska-{handle}-ev-aud-{sel_ev}"),
                                format!("Event {sel_ev} Audio"),
                                audio_h,
                                &["Audio", "SoundCue"],
                                true,
                                engine,
                                overlay,
                                move |new_h, cx| {
                                    let mut next = ev_au.clone();
                                    if let Some(obj) =
                                        next.get_mut(sel_ev).and_then(|x| x.as_object_mut())
                                    {
                                        obj.insert("audioHandle".to_string(), json!(new_h));
                                        if new_h != 0 {
                                            obj.insert("action".to_string(), json!(0));
                                        }
                                        apply_asset_patch(
                                            &eng_au,
                                            handle,
                                            json!({ "events": next }),
                                            cx,
                                        );
                                    }
                                },
                            ))
                    })
                    .into_any_element(),
            ))
            // Animation tracks grouped by bone.
            .child(ae_card(
                "ska-channels",
                "Animated Bone Channels",
                Icon::Layers,
                ACCENT_ANIMATION,
                render_joint_tree(&joints, ui_state, true),
            )),
    ));

    match part {
        AssetEditorPart::Canvas => left_col.into_any_element(),
        AssetEditorPart::Inspector => right_col.into_any_element(),
    }
}

/// Renders animation montage sections and their timing properties.
// Montage sections, slots and timeline controls.
pub fn render_animation_montage_editor(
    handle: u64,
    data: &Value,
    engine: &Rc<RefCell<EngineBridge>>,
    overlay: &Rc<RefCell<crate::ui::overlay::OverlayState>>,
    preview_state: &Rc<RefCell<AssetPreviewState>>,
    ui_state: &Rc<RefCell<SkeletalUiState>>,
    scroll_handle: &ScrollHandle,
    window: &Window,
    part: AssetEditorPart,
) -> AnyElement {
    let anim_h = json_u64(data, "animationHandle", 0);
    let skel_h = json_u64(data, "skeletonHandle", 0);
    let anim_time = json_f32(data, "animTime", 0.0);
    let notifies: Vec<Value> = data
        .get("notifies")
        .and_then(|v| v.as_array())
        .cloned()
        .unwrap_or_default();
    let masked: HashSet<i64> = data
        .get("maskedJoints")
        .and_then(|v| v.as_array())
        .map(|a| a.iter().filter_map(|x| x.as_i64()).collect())
        .unwrap_or_default();
    let joints: Vec<Value> = data
        .get("joints")
        .and_then(|v| v.as_array())
        .cloned()
        .unwrap_or_default();

    let (tab, sel_notif) = {
        let mut st = ui_state.borrow_mut();
        if !notifies.is_empty() && st.selected_notify >= notifies.len() {
            st.selected_notify = 0;
        }
        (st.montage_tab, st.selected_notify)
    };

    let tab_body: AnyElement = match tab {
        // Playback settings for the montage.
        0 => ae_card(
            "mont-settings",
            "Montage Settings",
            Icon::SlidersHorizontal,
            ACCENT_ANIMATION,
            div()
                .flex()
                .flex_col()
                .gap_1p5()
                .child(crate::ui::asset_slot::ui_asset_slot(
                    format!("mont-{handle}-clip"),
                    "Animation Clip",
                    anim_h,
                    &["SkeletalAnimation"],
                    true,
                    engine,
                    overlay,
                    {
                        let eng = engine.clone();
                        move |new_h, cx| {
                            apply_asset_patch(&eng, handle, json!({ "animationHandle": new_h }), cx)
                        }
                    },
                ))
                .child(crate::ui::asset_slot::ui_asset_slot(
                    format!("mont-{handle}-skel"),
                    "Skeleton",
                    skel_h,
                    &["Skeleton"],
                    true,
                    engine,
                    overlay,
                    {
                        let eng = engine.clone();
                        move |new_h, cx| {
                            apply_asset_patch(&eng, handle, json!({ "skeletonHandle": new_h }), cx)
                        }
                    },
                ))
                .child(ae_kv_row("Masked Joints", format!("{}", masked.len())))
                .child(ae_kv_row("Notifies", format!("{}", notifies.len())))
                .into_any_element(),
        ),
        1 => {
            let eng_add = engine.clone();
            let notifies_add = notifies.clone();
            let data_for_dur = data.clone();
            // Montage notify entries.
            let mut n_list = div().flex().flex_col().gap_1();
            for (idx, n) in notifies.iter().enumerate() {
                let nname = json_str(n, "name", "Notify");
                let ts = json_f32(n, "timestep", 0.0);
                let eng_del = engine.clone();
                let n_del = notifies.clone();
                let st_p = ui_state.clone();
                n_list = n_list.child(
                    div()
                        .id(ElementId::Name(format!("mont-n-{idx}").into()))
                        .h(px(24.0))
                        .px_2()
                        .rounded(px(RADIUS_SM))
                        .bg(c(if idx == sel_notif { SURFACE } else { PANEL_BG }))
                        .border_1()
                        .border_color(c(if idx == sel_notif {
                            ACCENT_PREFAB
                        } else {
                            BORDER_SUBTLE
                        }))
                        .flex()
                        .items_center()
                        .justify_between()
                        .cursor_pointer()
                        .on_click(move |_, _, cx| {
                            st_p.borrow_mut().selected_notify = idx;
                            cx.refresh_windows();
                        })
                        .child(
                            div()
                                .text_size(font_xs())
                                .text_color(c(TEXT))
                                .child(format!("{nname} @ {ts:.2}s")),
                        )
                        .child(
                            div()
                                .id(ElementId::Name(format!("mont-n-del-{idx}").into()))
                                .cursor_pointer()
                                .on_mouse_down(MouseButton::Left, |_, _, cx| cx.stop_propagation())
                                .on_click(move |_, _, cx| {
                                    let mut next = n_del.clone();
                                    if idx < next.len() {
                                        next.remove(idx);
                                        apply_asset_patch(
                                            &eng_del,
                                            handle,
                                            json!({ "notifies": next }),
                                            cx,
                                        );
                                    }
                                })
                                .child(lucide_icon(Icon::Trash2, 11.0, TEXT_MUTED)),
                        ),
                );
            }
            // Notifications placed along the montage timeline.
            ae_card(
                "mont-callbacks",
                "Montage Notifies",
                Icon::Volume2,
                ACCENT_AUDIO,
                div()
                    .flex()
                    .flex_col()
                    .gap_1p5()
                    .child(
                        ui_button(
                            "mont-add-n",
                            "+ Add Notify @ Playhead",
                            ButtonVariant::Primary,
                            ButtonSize::Xs,
                            None,
                        )
                        .on_click(move |_, _, cx| {
                            let mut next = notifies_add.clone();
                            let dur = json_f32(&data_for_dur, "duration", 1.0).max(1e-4);
                            let norm_t = (anim_time / dur).clamp(0.0, 1.0);
                            next.push(json!({
                                "timestep": norm_t,
                                "name": format!("Notify_{}", next.len()),
                                "actionType": 0,
                                "audioHandle": 0,
                            }));
                            apply_asset_patch(&eng_add, handle, json!({ "notifies": next }), cx);
                        }),
                    )
                    .child(n_list)
                    .when(sel_notif < notifies.len(), |d| {
                        let audio_h = json_u64(&notifies[sel_notif], "audioHandle", 0);
                        let n_action = json_i64(&notifies[sel_notif], "actionType", 0);
                        let n_name = json_str(&notifies[sel_notif], "name", "Notify");
                        let eng_act = engine.clone();
                        let n_act = notifies.clone();
                        let eng_au = engine.clone();
                        let n_au = notifies.clone();
                        d.child(ae_kv_row("Notify Name", n_name))
                            .child(ae_pill_choice_row(
                                "mont-ntf-action",
                                "Action",
                                &[("Audio", 0), ("Script", 1)],
                                n_action,
                                move |v, cx| {
                                    let mut next = n_act.clone();
                                    if let Some(obj) =
                                        next.get_mut(sel_notif).and_then(|x| x.as_object_mut())
                                    {
                                        obj.insert("actionType".to_string(), json!(v));
                                        apply_asset_patch(
                                            &eng_act,
                                            handle,
                                            json!({ "notifies": next }),
                                            cx,
                                        );
                                    }
                                },
                            ))
                            .child(crate::ui::asset_slot::ui_asset_slot(
                                format!("mont-{handle}-ntf-aud-{sel_notif}"),
                                format!("Notify {sel_notif} Audio"),
                                audio_h,
                                &["Audio", "SoundCue"],
                                true,
                                engine,
                                overlay,
                                move |new_h, cx| {
                                    let mut next = n_au.clone();
                                    if let Some(obj) =
                                        next.get_mut(sel_notif).and_then(|x| x.as_object_mut())
                                    {
                                        obj.insert("audioHandle".to_string(), json!(new_h));
                                        apply_asset_patch(
                                            &eng_au,
                                            handle,
                                            json!({ "notifies": next }),
                                            cx,
                                        );
                                    }
                                },
                            ))
                    })
                    .into_any_element(),
            )
        }
        _ => {
            let mut bp_rows = div().flex().flex_col().gap_1();
            for j in &joints {
                let jid = json_i64(j, "id", 0);
                let jname = json_str(j, "name", "Bone");
                let is_masked = masked.contains(&jid);
                let eng_t = engine.clone();
                let masked_c = masked.clone();
                bp_rows = bp_rows.child(ae_switch_row(
                    ElementId::Name(format!("mont-bp-{jid}").into()),
                    jname,
                    is_masked,
                    move |_, cx| {
                        let mut next: HashSet<i64> = masked_c.clone();
                        if next.contains(&jid) {
                            next.remove(&jid);
                        } else {
                            next.insert(jid);
                        }
                        let mut arr: Vec<i64> = next.into_iter().collect();
                        arr.sort_unstable();
                        apply_asset_patch(&eng_t, handle, json!({ "maskedJoints": arr }), cx);
                    },
                ));
            }
            // Bone groups included in the montage mask.
            ae_card(
                "mont-bodyparts",
                "Body Parts Mask",
                Icon::Layers,
                ACCENT_PREFAB,
                bp_rows.into_any_element(),
            )
        }
    };

    let st_t = ui_state.clone();
    let left_col = div().flex_1().min_w_0().h_full().flex().flex_col().child(
        div()
            .flex_1()
            .min_h_0()
            .p_2()
            .child(render_asset_preview_3d(
                "mont-prev",
                handle,
                engine,
                preview_state,
                window,
            )),
    );

    let right_col = div().size_full().bg(c(PANEL_BG)).child(scroll_area(
        "mont-scroll",
        scroll_handle,
        AxisMode::Both,
        crate::ui::panel_layout::asset_property_stack()
            .child(ae_pill_choice_row(
                "mont-tabs",
                "Section",
                &[("Settings", 0), ("Callbacks", 1), ("Body Parts", 2)],
                tab as i64,
                move |v, cx| {
                    st_t.borrow_mut().montage_tab = v.max(0) as usize;
                    cx.refresh_windows();
                },
            ))
            .child(tab_body),
    ));

    match part {
        AssetEditorPart::Canvas => left_col.into_any_element(),
        AssetEditorPart::Inspector => right_col.into_any_element(),
    }
}

/// Renders the timeline-only view for a skeletal animation asset.
// Standalone skeletal animation timeline pane.
pub fn render_skeletal_timeline_only(
    handle: u64,
    data: &Value,
    asset_type: &str,
    engine: &Rc<RefCell<EngineBridge>>,
    ui_state: &Rc<RefCell<SkeletalUiState>>,
) -> AnyElement {
    let name = json_str(data, "name", "Animation");
    let duration = json_f32(data, "duration", 1.0).max(0.05);
    let tps = json_f32(data, "ticksPerSeconds", 30.0).max(1.0);
    let anim_time = json_f32(data, "animTime", 0.0);
    let playing = json_bool(data, "animPlaying", false);
    let looping = json_bool(data, "animLoop", true);
    let speed = json_f32(data, "animSpeed", 1.0);

    let bone_tracks = ensure_bone_tracks_cached(handle, engine, ui_state);

    let eng_tl = engine.clone();
    let eng_play = engine.clone();
    let eng_stop = engine.clone();
    let eng_loop = engine.clone();
    let eng_spd = engine.clone();
    let eng_mv = engine.clone();
    let st_sel = ui_state.clone();

    let (id_prefix, markers, is_montage, source_items): (
        &'static str,
        Vec<TimelineMarker>,
        bool,
        Vec<Value>,
    ) = if asset_type == "AnimationMontage" {
        let notifies: Vec<Value> = data
            .get("notifies")
            .and_then(|v| v.as_array())
            .cloned()
            .unwrap_or_default();
        let m = notifies
            .iter()
            .enumerate()
            .map(|(i, n)| TimelineMarker {
                index: i,
                time: json_f32(n, "timestep", 0.0).clamp(0.0, 1.0) * duration,
                label: json_str(n, "name", "Notify"),
                kind: TimelineMarkerKind::NotifyCircle,
                has_audio: json_u64(n, "audioHandle", 0) != 0,
            })
            .collect();
        ("mont-tl", m, true, notifies)
    } else {
        let events: Vec<Value> = data
            .get("events")
            .and_then(|v| v.as_array())
            .cloned()
            .unwrap_or_default();
        let m = events
            .iter()
            .enumerate()
            .map(|(i, ev)| TimelineMarker {
                index: i,
                time: json_f32(ev, "time", 0.0).clamp(0.0, 1.0) * duration,
                label: json_str(ev, "name", "Event"),
                kind: TimelineMarkerKind::EventDiamond,
                has_audio: json_u64(ev, "audioHandle", 0) != 0,
            })
            .collect();
        ("ska-tl", m, false, events)
    };

    // Dedicated animation timeline surface.
    let timeline = render_anim_timeline(
        id_prefix,
        anim_time,
        duration,
        tps,
        playing,
        looping,
        speed,
        markers,
        &bone_tracks,
        &ui_state.borrow().timeline,
        AnimTimelineCallbacks {
            on_scrub: Rc::new(move |t, cx| {
                apply_asset_patch(&eng_tl, handle, json!({ "animTime": t }), cx);
            }),
            on_toggle_play: Rc::new(move |cx| {
                apply_asset_patch(&eng_play, handle, json!({ "animPlaying": !playing }), cx);
            }),
            on_stop: Rc::new(move |cx| {
                apply_asset_patch(
                    &eng_stop,
                    handle,
                    json!({ "animPlaying": false, "animTime": 0.0 }),
                    cx,
                );
            }),
            on_toggle_loop: Rc::new(move |cx| {
                apply_asset_patch(&eng_loop, handle, json!({ "animLoop": !looping }), cx);
            }),
            on_step_speed: Rc::new(move |ns, cx| {
                apply_asset_patch(&eng_spd, handle, json!({ "animSpeed": ns }), cx);
            }),
            on_select_marker: Rc::new(move |idx, cx| {
                if is_montage {
                    st_sel.borrow_mut().selected_notify = idx;
                } else {
                    st_sel.borrow_mut().selected_event = idx;
                }
                cx.refresh_windows();
            }),
            on_move_marker: Rc::new(move |idx, nt_sec, cx| {
                let mut next = source_items.clone();
                let norm_t = (nt_sec / duration).clamp(0.0, 1.0);
                if let Some(obj) = next.get_mut(idx).and_then(|x| x.as_object_mut()) {
                    if is_montage {
                        obj.insert("timestep".to_string(), json!(norm_t));
                        apply_asset_patch(&eng_mv, handle, json!({ "notifies": next }), cx);
                    } else {
                        obj.insert("time".to_string(), json!(norm_t));
                        apply_asset_patch(&eng_mv, handle, json!({ "events": next }), cx);
                    }
                }
            }),
        },
    );

    div()
        .size_full()
        .flex()
        .flex_col()
        .child(
            div()
                .h(px(22.0))
                .px_2p5()
                .bg(c(PANEL_BG))
                .border_b_1()
                .border_color(c(BORDER_SUBTLE))
                .flex()
                .items_center()
                .justify_between()
                .child(
                    div()
                        .text_size(font_xs())
                        .text_color(c(TEXT_SECONDARY))
                        .child(format!(
                            "{}: {name}",
                            if is_montage {
                                "Animation Montage"
                            } else {
                                "Skeletal Animation"
                            }
                        )),
                )
                .child(
                    div()
                        .text_size(font_xs())
                        .text_color(c(TEXT_MUTED))
                        .child(format!("Duration {duration:.2}s")),
                ),
        )
        .child(div().flex_1().min_h_0().child(timeline))
        .into_any_element()
}
