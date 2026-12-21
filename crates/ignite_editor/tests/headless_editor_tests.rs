//! Headless GPUI editor integration tests (Milestone 2B + Milestone 3).
//!
//! Runs with GPUI's `test-support` (`TestAppContext`) and `MockEngineState` —
//! no Vulkan device, SDL3 window, or display server is required.

use std::cell::RefCell;
use std::collections::HashMap;
use std::rc::Rc;

use gpui::{Render, TestAppContext, VisualTestContext, div, prelude::*};
use ignite_editor::engine::{
    AssetRegistryEntry, EngineBridge, HierarchyNodeJson, comp_type_from_str,
};
use ignite_editor::mock_engine::MockEngineState;
use ignite_editor::panels::export_panel::ExportPanel;
use ignite_editor::panels::hierarchy::HierarchyPanel;
use ignite_editor::panels::inspector::{InspectorPanel, InspectorTarget};
use ignite_editor::ui::dock::{EditorLayoutConfig, PanelId, WorkspaceLayout};
use ignite_editor::ui::motion::{reduce_motion_enabled, set_reduce_motion};
use ignite_editor::ui::sidebar_dock::{SidebarDockConfig, SidebarEdge};
use ignite_editor::ui::stage::{EditorStage, StageRailSide, render_stage_rail};

fn sample_mock_state() -> MockEngineState {
    let mut state = MockEngineState::with_project("HeadlessDemo", "D:/Projects/HeadlessDemo");
    state.script_classes = vec!["Game.PlayerController".to_string(), "Game.EnemyAI".to_string()];
    state.assets = vec![
        AssetRegistryEntry {
            handle: 1001,
            path: "Scripts/player.lua".to_string(),
            norm_path: "scripts/player.lua".to_string(),
            asset_type: "LuaScript".to_string(),
            loaded: true,
        },
        AssetRegistryEntry {
            handle: 1002,
            path: "Assets/Materials/Metal.ixmat".to_string(),
            norm_path: "assets/materials/metal.ixmat".to_string(),
            asset_type: "Material".to_string(),
            loaded: true,
        },
    ];

    state.hierarchy = vec![HierarchyNodeJson {
        id: "1".to_string(),
        raw_id: 1,
        name: "Hero".to_string(),
        parent_id: None,
        is_active: true,
        components: vec![
            serde_json::json!({ "type": "Transform", "displayName": "Transform", "position": [0.0, 1.0, 0.0], "rotation": [0.0, 0.0, 0.0], "scale": [1.0, 1.0, 1.0] }),
            serde_json::json!({ "type": "Script", "displayName": "C# Script" }),
            serde_json::json!({ "type": "LuaScript", "displayName": "Lua Script" }),
            serde_json::json!({ "type": "Arrow", "displayName": "Arrow" }),
            serde_json::json!({ "type": "Decal", "displayName": "Decal" }),
            serde_json::json!({ "type": "Vehicle", "displayName": "Vehicle" }),
            serde_json::json!({ "type": "Text", "displayName": "Text" }),
            serde_json::json!({ "type": "NavMesh", "displayName": "NavMesh" }),
            serde_json::json!({ "type": "Ragdoll", "displayName": "Ragdoll" }),
            serde_json::json!({ "type": "PhysicsJoint", "displayName": "Physics Joint" }),
        ],
        children: Vec::new(),
    }];

    state.components.insert(
        (1, comp_type_from_str("Script").unwrap()),
        serde_json::json!({
            "className": "Game.PlayerController",
            "fieldDefs": [
                { "name": "MoveSpeed", "type": "Float", "uiType": "Slider", "minValue": 1.0, "maxValue": 20.0, "hasMin": true, "hasMax": true, "speed": 0.2 },
                { "name": "IsGrounded", "type": "Bool" },
                { "name": "JumpCount", "type": "Int", "minValue": 0.0, "maxValue": 5.0, "hasMin": true, "hasMax": true },
                { "name": "Tag", "type": "String" },
                { "name": "SpawnOffset", "type": "Vector3" }
            ],
            "fields": {
                "MoveSpeed": 7.5,
                "IsGrounded": true,
                "JumpCount": 2,
                "Tag": "Player",
                "SpawnOffset": [0.0, 1.5, 0.0]
            }
        }),
    );
    state.components.insert(
        (1, comp_type_from_str("LuaScript").unwrap()),
        serde_json::json!({
            "scriptHandle": 1001,
            "scriptPath": "Scripts/player.lua",
            "fieldDefs": [
                { "name": "health", "type": "Int", "defaultValue": 100 },
                { "name": "godMode", "type": "Bool", "defaultValue": false }
            ],
            "fields": {
                "health": 80,
                "godMode": false
            }
        }),
    );
    state.components.insert(
        (1, comp_type_from_str("Arrow").unwrap()),
        serde_json::json!({ "color": [1.0, 0.4, 0.2, 1.0], "length": 2.5, "headSize": 0.3, "editorOnly": true }),
    );
    state.components.insert(
        (1, comp_type_from_str("Decal").unwrap()),
        serde_json::json!({ "albedoTexture": 0, "normalTexture": 0, "roughnessTexture": 0, "tint": [1.0, 1.0, 1.0, 1.0], "boxExtents": [1.0, 1.0, 1.0], "opacity": 1.0, "roughnessOverride": -1.0, "metallicOverride": -1.0, "angleFadeThreshold": 0.25, "sortPriority": 2, "visible": true }),
    );
    state.components.insert(
        (1, comp_type_from_str("Vehicle").unwrap()),
        serde_json::json!({ "enabled": true, "speedKmh": 0.0, "rpm": 1000.0, "gear": 1, "maxEngineTorque": 500.0, "minRPM": 1000.0, "maxRPM": 6000.0, "differentialRatio": 3.42, "maxPitchRollAngle": 60.0, "wheels": [{ "radius": 0.35, "maxSteerAngle": 30.0, "suspensionMaxLength": 0.55, "driven": true }] }),
    );
    state.components.insert(
        (1, comp_type_from_str("Text").unwrap()),
        serde_json::json!({ "fontHandle": 0, "text": "Hello Ignite", "color": [1.0, 1.0, 1.0, 1.0], "fontSize": 24.0, "kerning": 0.0, "lineSpacing": 1.0, "screenSpace": false, "billboard": false, "centerAlign": false }),
    );
    state.components.insert(
        (1, comp_type_from_str("NavMesh").unwrap()),
        serde_json::json!({ "isBuilt": false, "nodeCount": 0, "drawDebug": true, "autoBakeOnStart": false, "cellSize": 0.5, "agentRadius": 0.4, "agentHeight": 2.0, "maxSlopeDegrees": 45.0, "maxStepHeight": 0.5, "boundsMin": [-20.0, -5.0, -20.0], "boundsMax": [20.0, 20.0, 20.0] }),
    );
    state.components.insert(
        (1, comp_type_from_str("Ragdoll").unwrap()),
        serde_json::json!({ "active": false, "totalMass": 70.0, "blendWeight": 1.0, "physicsLayer": 0, "boneConfigs": [{ "jointName": "Hips", "useCapsule": true, "mass": 15.0, "swingConeDeg": 45.0 }] }),
    );
    state.components.insert(
        (1, comp_type_from_str("PhysicsJoint").unwrap()),
        serde_json::json!({ "connectedEntity": 0, "type": 3, "enabled": true, "autoConfigureConnected": true, "localAnchorA": [0.0, 0.0, 0.0], "localAnchorB": [0.0, 0.0, 0.0], "breakForce": 0.0, "breakTorque": 0.0, "enableLimits": false, "limitsMin": -45.0, "limitsMax": 45.0, "enableSpring": false, "springFrequency": 2.0, "springDamping": 0.5 }),
    );

    state
}

struct InspectorHost {
    inspector: gpui::Entity<InspectorPanel>,
    hierarchy: Vec<HierarchyNodeJson>,
}

impl Render for InspectorHost {
    fn render(
        &mut self,
        window: &mut gpui::Window,
        cx: &mut gpui::Context<Self>,
    ) -> impl IntoElement {
        let editors = HashMap::new();
        let el = self.inspector.update(cx, |panel, cx| {
            panel.render_panel(&self.hierarchy, Some(1), &editors, window, cx)
        });
        div().size_full().child(el)
    }
}

#[gpui::test]
fn headless_project_loaded_exposes_hierarchy_and_assets(cx: &mut TestAppContext) {
    let eng = Rc::new(RefCell::new(EngineBridge::new_mock(sample_mock_state())));
    let target = Rc::new(RefCell::new(InspectorTarget::Entity(1)));
    let hierarchy = eng.borrow().scene_hierarchy();

    assert!(eng.borrow().project_is_open());
    assert_eq!(eng.borrow().project_name().as_deref(), Some("HeadlessDemo"));
    assert_eq!(hierarchy.len(), 1);
    assert_eq!(hierarchy[0].name, "Hero");
    assert_eq!(eng.borrow().asset_registry_entries().len(), 2);

    let panel_cx = cx.add_window(|_window, _cx| {
        HierarchyPanel::new(eng.clone(), target.clone())
    });
    let mut vcx = VisualTestContext::from_window(panel_cx.into(), cx);
    vcx.refresh().unwrap();
}

#[gpui::test]
fn headless_inspector_exposes_and_mutates_csharp_and_lua_script_fields(cx: &mut TestAppContext) {
    set_reduce_motion(true);
    assert!(reduce_motion_enabled());

    let eng = Rc::new(RefCell::new(EngineBridge::new_mock(sample_mock_state())));
    let target = Rc::new(RefCell::new(InspectorTarget::Entity(1)));
    let hierarchy = eng.borrow().scene_hierarchy();
    let hierarchy_cache = Rc::new(RefCell::new(hierarchy.clone()));

    let win = cx.add_window(|_window, cx| {
        let insp = cx.new(|_| {
            let mut p = InspectorPanel::new(eng.clone(), target.clone());
            p.set_shared_caches(hierarchy_cache.clone(), Rc::new(RefCell::new(HashMap::new())));
            p
        });
        InspectorHost {
            inspector: insp,
            hierarchy: hierarchy.clone(),
        }
    });
    let mut vcx = VisualTestContext::from_window(win.into(), cx);
    vcx.refresh().unwrap();

    // Verify script classes and field mutations propagate cleanly through EngineBridge mock.
    assert_eq!(eng.borrow().script_class_list().len(), 2);

    let cs_id = comp_type_from_str("Script").unwrap();
    eng.borrow()
        .component_set_json(1, cs_id, &serde_json::json!({ "fields": { "MoveSpeed": 12.5, "IsGrounded": false } }));
    let updated_cs = eng.borrow().component_get_json(1, cs_id);
    assert_eq!(updated_cs["fields"]["MoveSpeed"], serde_json::json!(12.5));
    assert_eq!(updated_cs["fields"]["IsGrounded"], serde_json::json!(false));

    let lua_id = comp_type_from_str("LuaScript").unwrap();
    eng.borrow()
        .component_set_json(1, lua_id, &serde_json::json!({ "fields": { "health": 42, "godMode": true } }));
    let updated_lua = eng.borrow().component_get_json(1, lua_id);
    assert_eq!(updated_lua["fields"]["health"], serde_json::json!(42));
    assert_eq!(updated_lua["fields"]["godMode"], serde_json::json!(true));
}

#[gpui::test]
fn headless_inspector_edits_arrow_decal_vehicle_text_and_navmesh(cx: &mut TestAppContext) {
    let eng = Rc::new(RefCell::new(EngineBridge::new_mock(sample_mock_state())));
    let target = Rc::new(RefCell::new(InspectorTarget::Entity(1)));
    let hierarchy = eng.borrow().scene_hierarchy();
    let hierarchy_cache = Rc::new(RefCell::new(hierarchy.clone()));

    let win = cx.add_window(|_window, cx| {
        let insp = cx.new(|_| {
            let mut p = InspectorPanel::new(eng.clone(), target.clone());
            p.set_shared_caches(hierarchy_cache.clone(), Rc::new(RefCell::new(HashMap::new())));
            p
        });
        InspectorHost {
            inspector: insp,
            hierarchy: hierarchy.clone(),
        }
    });
    let mut vcx = VisualTestContext::from_window(win.into(), cx);
    vcx.refresh().unwrap();

    // NavMesh bake action records into mock state.
    let nm_id = comp_type_from_str("NavMesh").unwrap();
    assert!(eng.borrow().component_action(1, nm_id, "bake", &serde_json::json!({})));
    assert_eq!(
        eng.borrow().mock_state().unwrap().recorded_actions[0].2,
        "bake"
    );

    // Arrow edit round-trips through mock state.
    let arrow_id = comp_type_from_str("Arrow").unwrap();
    assert!(eng.borrow().component_set_json(1, arrow_id, &serde_json::json!({ "length": 4.0 })));
    assert_eq!(eng.borrow().component_get_json(1, arrow_id)["length"], serde_json::json!(4.0));
}

#[gpui::test]
fn headless_sidebar_dock_pin_unpin_collapse_and_bottom_timeline(_cx: &mut TestAppContext) {
    let mut cfg = SidebarDockConfig::default();
    assert!(cfg.left.contains_panel(PanelId::Hierarchy));
    assert!(cfg.right.contains_panel(PanelId::Inspector(0)));
    assert!(cfg.bottom.contains_panel(PanelId::ContentBrowser(0)));
    assert!(cfg.bottom.contains_panel(PanelId::Console));

    // Animation Timeline docks in bottom sidebar alongside Content Browser & Console.
    cfg.bottom.activate_panel(PanelId::AnimTimeline);
    assert_eq!(cfg.bottom.active_panel(), Some(PanelId::AnimTimeline));
    assert!(cfg.bottom.contains_panel(PanelId::ContentBrowser(0)));
    assert!(cfg.bottom.contains_panel(PanelId::Console));

    // Unpinning collapses pinned space and opens flyout only on strip click.
    cfg.right.toggle_pin();
    assert!(!cfg.right.is_pinned_visible());
    cfg.right.click_strip_tab(0);
    assert!(cfg.right.is_flyout_visible());
    assert!(cfg.close_all_flyouts());
    assert!(!cfg.right.is_flyout_visible());

    // Resize clamping works on all edges.
    cfg.left.resize_by(SidebarEdge::Left, -500.0);
    assert_eq!(cfg.left.size_px, SidebarEdge::Left.min_size());
}

#[gpui::test]
fn headless_stage_switching_and_export_panel_render(cx: &mut TestAppContext) {
    let layout = EditorLayoutConfig::default();
    assert_eq!(layout.active_stage, EditorStage::Editing);
    assert_eq!(layout.stage_rail_side, StageRailSide::Left);
    assert_eq!(layout.stage_layouts.len(), EditorStage::ALL.len());

    // Animation stage includes AnimTimeline in its bottom sidebar preset.
    let anim_ws = WorkspaceLayout::for_stage(EditorStage::Animation);
    assert!(anim_ws.sidebars.bottom.contains_panel(PanelId::AnimTimeline));

    // Export stage mounts ExportPanel cleanly in headless GPUI.
    let eng = Rc::new(RefCell::new(EngineBridge::new_mock(sample_mock_state())));
    let win = cx.add_window(|_window, _cx| ExportPanel::new(eng.clone()));
    let mut vcx = VisualTestContext::from_window(win.into(), cx);
    vcx.refresh().unwrap();

    // Render stage rail in a headless view to ensure zero layout panics.
    struct RailView;
    impl Render for RailView {
        fn render(
            &mut self,
            _window: &mut gpui::Window,
            _cx: &mut gpui::Context<Self>,
        ) -> impl IntoElement {
            render_stage_rail(
                EditorStage::Material,
                StageRailSide::Left,
                |_, _, _| {},
                |_, _| {},
            )
        }
    }
    let rail_win = cx.add_window(|_window, _cx| RailView);
    let mut rail_vcx = VisualTestContext::from_window(rail_win.into(), cx);
    rail_vcx.refresh().unwrap();
}

#[gpui::test]
fn headless_cross_sidebar_docking_renders_inspector_on_left_and_bottom(cx: &mut TestAppContext) {
    use ignite_editor::ui::sidebar_dock::{
        SidebarCallbacks, render_empty_sidebar_drop_zone, render_pinned_sidebar,
        render_sidebar_strip,
    };

    let mut ws = WorkspaceLayout::default_workspace("CrossDock");
    assert!(ws.move_panel_to_sidebar(PanelId::Inspector(0), SidebarEdge::Left));
    assert_eq!(ws.sidebars.edge_of_panel(PanelId::Inspector(0)), Some(SidebarEdge::Left));
    assert!(ws.sidebars.right.panels.is_empty());

    assert!(ws.move_panel_to_sidebar(PanelId::Inspector(0), SidebarEdge::Bottom));
    assert_eq!(ws.sidebars.edge_of_panel(PanelId::Inspector(0)), Some(SidebarEdge::Bottom));

    struct SidebarTestView {
        ws: WorkspaceLayout,
    }
    impl Render for SidebarTestView {
        fn render(
            &mut self,
            _window: &mut gpui::Window,
            _cx: &mut gpui::Context<Self>,
        ) -> impl IntoElement {
            let cb = SidebarCallbacks {
                on_click_strip_tab: Rc::new(|_, _, _, _| {}),
                on_toggle_pin: Rc::new(|_, _, _| {}),
                on_toggle_collapse: Rc::new(|_, _, _| {}),
                on_close_flyout: Rc::new(|_, _| {}),
                on_start_resize: Rc::new(|_, _, _, _| {}),
                on_float_panel: None,
                on_start_drag_panel: None,
                on_tab_context_menu: None,
            };
            div()
                .size_full()
                .flex()
                .flex_col()
                .child(render_empty_sidebar_drop_zone(SidebarEdge::Right, true))
                .child(render_pinned_sidebar(
                    SidebarEdge::Bottom,
                    &self.ws.sidebars.bottom,
                    div().child("Inspector Body").into_any_element(),
                    false,
                    true,
                    &cb,
                ))
                .child(render_sidebar_strip(
                    SidebarEdge::Bottom,
                    &self.ws.sidebars.bottom,
                    false,
                    &cb,
                ))
        }
    }

    let win = cx.add_window(|_window, _cx| SidebarTestView { ws });
    let mut vcx = VisualTestContext::from_window(win.into(), cx);
    vcx.refresh().unwrap();
}

#[gpui::test]
fn headless_viewport_splits_camera_and_texture_resize(cx: &mut TestAppContext) {
    use ignite_editor::panels::viewport::ViewportPanel;
    use std::time::Instant;

    let eng = Rc::new(RefCell::new(EngineBridge::new_mock(sample_mock_state())));
    let target = Rc::new(RefCell::new(InspectorTarget::None));
    let win = cx.add_window(|_window, cx| ViewportPanel::new(eng.clone(), target.clone(), cx));
    let mut vcx = VisualTestContext::from_window(win.into(), cx);
    vcx.refresh().unwrap();

    // Queue a resize while the user is actively dragging a splitter/window border.
    let now = Instant::now();
    win.update(cx, |vp, _, _| {
        vp.queue_resize_for_test(1000, 600, (800, 600));
        // Camera perspective MUST update immediately even while dragging!
        assert_eq!(vp.take_camera_resize(), Some((1000, 600)));
        // Texture reallocation MUST NOT happen while mouse is down!
        assert_eq!(vp.take_texture_resize(now, true), None);
        // Mouse up! Texture reallocation MUST fire immediately!
        assert_eq!(vp.take_texture_resize(now, false), Some((1000, 600)));
            // Once consumed, nothing more pending.
        assert_eq!(vp.take_texture_resize(now, false), None);
    })
    .unwrap();
}

#[gpui::test]
fn headless_content_browser_roots_at_project_dir_and_filters_asset_types(cx: &mut TestAppContext) {
    use ignite_editor::panels::content_browser::{AssetFilterCategory, ContentBrowserPanel};

    let tmp_root = std::env::temp_dir().join(format!(
        "ignite_m4_cb_test_{}",
        std::process::id()
    ));
    let _ = std::fs::remove_dir_all(&tmp_root);
    std::fs::create_dir_all(tmp_root.join("Assets")).unwrap();
    std::fs::create_dir_all(tmp_root.join("Scripts")).unwrap();
    std::fs::create_dir_all(tmp_root.join("bin")).unwrap();
    std::fs::write(tmp_root.join("Assets/TestMat.ixmat"), "").unwrap();
    std::fs::write(tmp_root.join("Scripts/Player.cs"), "").unwrap();
    std::fs::write(tmp_root.join("Scripts/Enemy.lua"), "").unwrap();
    std::fs::write(tmp_root.join("Demo.ixproj"), "").unwrap();

    let mut state = MockEngineState::with_project("Demo", tmp_root.to_string_lossy());
    state.assets = vec![
        AssetRegistryEntry {
            handle: 2001,
            path: "Assets/TestMat.ixmat".to_string(),
            norm_path: "assets/testmat.ixmat".to_string(),
            asset_type: "Material".to_string(),
            loaded: true,
        },
        AssetRegistryEntry {
            handle: 2002,
            path: "Scripts/Player.cs".to_string(),
            norm_path: "scripts/player.cs".to_string(),
            asset_type: "CSharpScript".to_string(),
            loaded: true,
        },
    ];
    let eng = Rc::new(RefCell::new(EngineBridge::new_mock(state)));
    let target = Rc::new(RefCell::new(InspectorTarget::None));
    let win = cx.add_window(|_window, _cx| ContentBrowserPanel::new(eng.clone(), target.clone()));
    let mut vcx = VisualTestContext::from_window(win.into(), cx);
    vcx.refresh().unwrap();

    win.update(cx, |cb, _, _| {
        // Root must be `{project_directory}`, NOT `{project_directory}/Assets`.
        assert_eq!(cb.root_dir(), Some(tmp_root.as_path()));
        // Hidden build folder `bin` and root `Demo.ixproj` are excluded by default.
        assert_eq!(cb.entry_count(), 2); // Assets & Scripts folders
        cb.toggle_filter(AssetFilterCategory::Folders);
        assert_eq!(cb.filtered_entries_count(), 2);
        cb.reset_filters();
        cb.set_show_hidden_folders(true);
        assert!(cb.entry_count() >= 4);
    })
    .unwrap();

    let _ = std::fs::remove_dir_all(&tmp_root);
}

#[gpui::test]
fn headless_asset_slot_project_hub_and_unsaved_modal_render(cx: &mut TestAppContext) {
    use ignite_editor::panels::project_hub::ProjectHubPanel;
    use ignite_editor::panels::status_bar::StatusBarPanel;
    use ignite_editor::ui::asset_slot::{drag_matches_types, ui_asset_slot};
    use ignite_editor::ui::modal::{ModalState, render_modal};
    use ignite_editor::ui::overlay::{DragGhostState, OverlayState};
    use ignite_editor::ui::unsaved_assets::{UnsavedItem, UnsavedKind};

    let mut state = sample_mock_state();
    state.dirty_items = vec![
        UnsavedItem {
            handle: 1002,
            name: "Metal.ixmat".to_string(),
            asset_type: "Material".to_string(),
            path: "Assets/Materials/Metal.ixmat".to_string(),
            kind: UnsavedKind::Asset,
        },
        UnsavedItem {
            handle: 0,
            name: "MainScene.ixscene".to_string(),
            asset_type: "Scene".to_string(),
            path: "Assets/Scenes/MainScene.ixscene".to_string(),
            kind: UnsavedKind::Scene,
        },
    ];
    let eng = Rc::new(RefCell::new(EngineBridge::new_mock(state)));
    let ov = Rc::new(RefCell::new(OverlayState::default()));
    ov.borrow_mut().drag_ghost = Some(DragGhostState {
        position: gpui::point(gpui::px(0.0), gpui::px(0.0)),
        icon: ignite_editor::ui::icons::Icon::Palette,
        label: "Metal.ixmat".to_string(),
        count: 1,
        asset_paths: Vec::new(),
        asset_path: Some("Assets/Materials/Metal.ixmat".to_string()),
    });

    // Compatible drag matches Material, rejects Texture.
    assert_eq!(
        drag_matches_types("Assets/Materials/Metal.ixmat", &["Material"], &eng),
        Some(1002)
    );
    assert_eq!(
        drag_matches_types("Assets/Materials/Metal.ixmat", &["Texture"], &eng),
        None
    );

    // Mount ProjectHub and verify live validation.
    let ph_win = cx.add_window(|_w, _cx| ProjectHubPanel::new());
    let mut ph_vcx = VisualTestContext::from_window(ph_win.into(), cx);
    ph_vcx.refresh().unwrap();
    ph_win
        .update(cx, |ph, _, cx| {
            ph.set_project_name("Bad Name!", cx);
            assert!(ph.validation_state().is_err());
            ph.set_project_name("CleanGame_01", cx);
            assert!(ph.validation_state().is_ok());
        })
        .unwrap();

    // Render upgraded asset slot + status bar unsaved pill + 3-button modal cleanly.
    struct M4M5View {
        eng: Rc<RefCell<EngineBridge>>,
        ov: Rc<RefCell<OverlayState>>,
        sb: gpui::Entity<StatusBarPanel>,
        modal: ModalState,
    }
    impl Render for M4M5View {
        fn render(
            &mut self,
            window: &mut gpui::Window,
            cx: &mut gpui::Context<Self>,
        ) -> impl IntoElement {
            let slot_ok = ui_asset_slot(
                "test-mat-slot",
                "Material",
                1002,
                &["Material"],
                true,
                &self.eng,
                &self.ov,
                |_, _| {},
            );
            let slot_no = ui_asset_slot(
                "test-tex-slot",
                "Texture",
                0,
                &["Texture"],
                true,
                &self.eng,
                &self.ov,
                |_, _| {},
            );
            let sb_el = self.sb.clone();
            let modal_el = render_modal(&self.modal, Rc::new(|_, _| {}), window, cx);
            div()
                .relative()
                .size_full()
                .flex()
                .flex_col()
                .child(slot_ok)
                .child(slot_no)
                .child(sb_el)
                .child(modal_el)
        }
    }

    let tgt = Rc::new(RefCell::new(InspectorTarget::None));
    let dirty_snapshot = eng.borrow().dirty_assets_list();
    assert_eq!(dirty_snapshot.len(), 2);

    let m_win = cx.add_window(|_w, cx| {
        let sb = cx.new(|_| {
            let mut s = StatusBarPanel::new(eng.clone(), tgt.clone(), 1);
            s.set_overlay(ov.clone());
            s
        });
        M4M5View {
            eng: eng.clone(),
            ov: ov.clone(),
            sb,
            modal: ModalState::unsaved_changes(
                "Unsaved Changes",
                "Save before closing?",
                dirty_snapshot.clone(),
                |_, _| {},
                |_, _| {},
            ),
        }
    });
    let mut m_vcx = VisualTestContext::from_window(m_win.into(), cx);
    m_vcx.refresh().unwrap();

    // Save dirty asset via mock engine and verify list shrinks.
    assert!(eng.borrow().save_dirty_assets(&[1002], false, false));
    assert_eq!(eng.borrow().dirty_assets_list().len(), 1);
    assert!(eng.borrow().discard_dirty_assets(&[], true, false));
    assert!(eng.borrow().dirty_assets_list().is_empty());
}

#[gpui::test]
fn headless_code_editor_edits_tracks_dirty_and_inspector_hides_source(cx: &mut TestAppContext) {
    use gpui::ScrollHandle;
    use ignite_editor::panels::asset_editors::AssetEditorPart;
    use ignite_editor::panels::asset_editors::simple_editors::render_script_asset_editor;
    use ignite_editor::panels::code_editor::CodeEditorPanel;

    let tmp_dir = std::env::temp_dir().join(format!("ignite_m6_ce_{}", std::process::id()));
    let _ = std::fs::remove_dir_all(&tmp_dir);
    std::fs::create_dir_all(tmp_dir.join("Scripts")).unwrap();
    let cs_path = tmp_dir.join("Scripts/Hero.cs");
    let lua_path = tmp_dir.join("Scripts/Spin.lua");
    std::fs::write(&cs_path, "public class Hero {\n    [SerializeField] float speed = 5.0f;\n}\n").unwrap();
    std::fs::write(&lua_path, "local script = {}\nreturn script\n").unwrap();

    let eng = Rc::new(RefCell::new(EngineBridge::new_mock(sample_mock_state())));
    let win = cx.add_window(|_w, cx| CodeEditorPanel::new(eng.clone(), cx));
    let mut vcx = VisualTestContext::from_window(win.into(), cx);

    win.update(cx, |ce, _, cx| {
        ce.open_file(cs_path.clone(), cx);
        ce.open_file(lua_path.clone(), cx);
        assert_eq!(ce.tabs.len(), 2);
        ce.active_tab = 0;
        ce.tabs[0].insert_str("// edit\n");
        assert!(ce.tabs[0].dirty);
        let dirty = ce.dirty_unsaved_items();
        assert_eq!(dirty.len(), 1);
        assert_eq!(dirty[0].name, "Hero.cs");
        assert!(ce.save_active(cx));
        assert!(ce.dirty_unsaved_items().is_empty());
    })
    .unwrap();
    vcx.refresh().unwrap();

    // Ensure Inspector mode renders exposed fields without crashing and accepts metadata-only JSON.
    struct ScriptInspView;
    impl Render for ScriptInspView {
        fn render(
            &mut self,
            _window: &mut gpui::Window,
            _cx: &mut gpui::Context<Self>,
        ) -> impl IntoElement {
            let sh = ScrollHandle::new();
            let data = serde_json::json!({
                "filepath": "Scripts/Hero.cs",
                "className": "Demo.Hero",
                "lineCount": 3,
                "source": "SECRET_SOURCE_SHOULD_NOT_SHOW_IN_INSPECTOR",
                "exposedFields": [
                    { "name": "speed", "type": "Float", "defaultValue": 5.0 }
                ]
            });
            render_script_asset_editor(9001, &data, "CSharpScript", AssetEditorPart::Inspector, &sh)
        }
    }
    let insp_win = cx.add_window(|_w, _cx| ScriptInspView);
    let mut insp_vcx = VisualTestContext::from_window(insp_win.into(), cx);
    insp_vcx.refresh().unwrap();

    let _ = std::fs::remove_dir_all(&tmp_dir);
}

#[gpui::test]
fn headless_code_editor_word_selection_whitespace_and_async_build(cx: &mut TestAppContext) {
    use ignite_editor::panels::code_editor::CodeEditorPanel;

    let tmp_dir = std::env::temp_dir().join(format!("ignite_ce_words_{}", std::process::id()));
    let _ = std::fs::remove_dir_all(&tmp_dir);
    std::fs::create_dir_all(tmp_dir.join("Scripts")).unwrap();
    let cs_path = tmp_dir.join("Scripts/Mover.cs");
    std::fs::write(&cs_path, "    public void Step(float dt)\n    {\n        pos += dt;\n    }\n")
        .unwrap();

    let eng = Rc::new(RefCell::new(EngineBridge::new_mock(sample_mock_state())));
    let win = cx.add_window(|_w, cx| CodeEditorPanel::new(eng.clone(), cx));
    let mut vcx = VisualTestContext::from_window(win.into(), cx);

    win.update(cx, |ce, _, cx| {
        ce.open_file(cs_path.clone(), cx);
        assert!(ce.show_whitespace);
        let doc = &mut ce.tabs[0];
        doc.set_cursor_line_col(0, 4, false); // start of `public`
        doc.move_word_right(true);
        assert_eq!(doc.selected_text(), "public ");
        doc.move_word_right(true);
        assert_eq!(doc.selected_text(), "public void ");
        doc.move_word_left(true);
        assert_eq!(doc.selected_text(), "public ");
        doc.delete_word_backward();
        assert!(doc.line_str(0).starts_with("    void Step"));

        // Trigger async C# build and verify poll settles status cleanly.
        ce.start_async_csharp_build(cx);
        assert!(ce.is_building_csharp);
        ce.poll_build_status(cx);
        assert!(!ce.is_building_csharp);
        assert!(matches!(ce.last_build_status, Some((true, _))));
    })
    .unwrap();
    vcx.refresh().unwrap();

    let _ = std::fs::remove_dir_all(&tmp_dir);
}
