// Copyright (c) 2026 Evangelion Manuhutu | IGNITE STUDIO

#include "pch.hpp"
#include "panels/inspector/inspector_component_registry.hpp"
#include "panels/scene_panel.hpp"
#include "panels/content_browser_panel.hpp"
#include "editor_layer.hpp"
#include "ignite/asset/asset_manager.hpp"
#include "ignite/asset/asset_importer.hpp"
#include "ignite/audio/fmod_sound.hpp"
#include "ignite/audio/fmod_dsp.hpp"
#include "ignite/core/application.hpp"
#include "ignite/core/signal_bus.hpp"
#include "ignite/core/signals/asset_signal.hpp"
#include "ignite/core/platform_utils.hpp"
#include "ignite/graphics/texture.hpp"
#include "ignite/graphics/font.hpp"
#include "ignite/graphics/objects/mesh.hpp"
#include "ignite/graphics/objects/material_2d.hpp"
#include "ignite/graphics/gi/gi_baker.hpp"
#include "ignite/animation/animator/animator_controller.hpp"
#include "ignite/scene/scene_manager.hpp"
#include "ignite/scene/prefab.hpp"
#include "ignite/scene/sprite_sheet.hpp"
#include "ignite/scene/component_property_command.hpp"
#include "ignite/scripting/script_engine.hpp"
#include "ignite/scripting/script_field.hpp"
#include "ignite/scripting/script_instance.hpp"
#include "ignite/scripting/lua/lua_script.hpp"
#include "ignite/scripting/lua/lua_script_runtime.hpp"
#include "ignite/terrain/terrain_builder.hpp"
#include "ignite/globals/globals.hpp"
#include "ext/editor_ui.hpp"
#include "ext/imgui_knobs.hpp"
#include "ext/imgui_orientation.hpp"
#include "states.hpp"

#include <glm/gtc/type_ptr.hpp>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <format>

namespace ignite
{
    void RegisterCoreComponentDrawers(InspectorComponentRegistry &registry)
    {
        registry.Register(CompType_Transform, "Transform", 10, [](InspectorContext &ctx)
        {
            Scene *m_Scene = ctx.scene;
            EditorLayer *m_EditorLayer = ctx.editorLayer;
            Entity selectedEntity = ctx.entity;
            AssetManager *assetManager = ctx.assetManager;
            Project *project = m_EditorLayer ? m_EditorLayer->GetActiveProject().get() : nullptr;
            (void)m_Scene; (void)m_EditorLayer; (void)selectedEntity; (void)assetManager; (void)project;

            ctx.RenderComponent<TransformComponent>("Transform", [&]()
            {
                auto &comp = selectedEntity.GetComponent<TransformComponent>();

                // Snapshot before the user starts dragging.
                // IsItemActivated() fires on the FIRST click frame before any value changes,
                // so it must be checked AFTER the widget call, unconditionally.
                auto &s_TransformBefore = ctx.scratch->transformBefore;

                UI::State translationState = UI::DrawVec3Control("Translation", comp.local.translation, 0.025f, 0.0f);
                if (translationState.isItemActivated)            s_TransformBefore = comp;
                if (translationState.isItemEdited)               comp.dirty = true;
                if (translationState.isItemDeactivatedAfterEdit) CommandManager::AddCommand(CreateScope<ComponentPropertyCommand<TransformComponent>>(m_Scene, selectedEntity.GetUUID(), s_TransformBefore, comp));

                auto &s_RotationEditEntity = ctx.scratch->rotationEditEntity;
                auto &s_RotationEditEuler = ctx.scratch->rotationEditEuler;
                auto &s_RotationEditing = ctx.scratch->rotationEditing;

                if (s_RotationEditEntity != selectedEntity.GetUUID())
                {
                    s_RotationEditEntity = selectedEntity.GetUUID();
                    s_RotationEditEuler = eulerAngles(comp.local.rotation);
                    s_RotationEditing = false;
                }

                if (!s_RotationEditing)
                {
                    s_RotationEditEuler = eulerAngles(comp.local.rotation);
                }

                UI::State rotationState = UI::DrawVec3Control("Rotation", s_RotationEditEuler, 0.025f, 0.0f);
                if (rotationState.isItemActivated)            s_TransformBefore = comp;
                if (rotationState.isItemActivated)            s_RotationEditing = true;
                if (rotationState.isItemEdited)               { comp.local.rotation = glm::quat(s_RotationEditEuler); comp.dirty = true; }
                if (rotationState.isItemDeactivatedAfterEdit) { CommandManager::AddCommand(CreateScope<ComponentPropertyCommand<TransformComponent>>(m_Scene, selectedEntity.GetUUID(), s_TransformBefore, comp)); s_RotationEditing = false; }

                UI::State scaleState = UI::DrawVec3Control("Scale", comp.local.scale, 0.025f, 1.0f);
                if (scaleState.isItemActivated)            s_TransformBefore = comp;
                if (scaleState.isItemEdited)               comp.dirty = true;
                if (scaleState.isItemDeactivatedAfterEdit) CommandManager::AddCommand(CreateScope<ComponentPropertyCommand<TransformComponent>>(m_Scene, selectedEntity.GetUUID(), s_TransformBefore, comp));
            }, false); // false: not allowed to remove the component
        });

        registry.Register(CompType_Rendering, "Rendering", 20, [](InspectorContext &ctx)
        {
            Scene *m_Scene = ctx.scene;
            EditorLayer *m_EditorLayer = ctx.editorLayer;
            Entity selectedEntity = ctx.entity;
            AssetManager *assetManager = ctx.assetManager;
            Project *project = m_EditorLayer ? m_EditorLayer->GetActiveProject().get() : nullptr;
            (void)m_Scene; (void)m_EditorLayer; (void)selectedEntity; (void)assetManager; (void)project;

            ctx.RenderComponent<RenderingComponent>("Rendering", [&]()
            {
                auto &comp = selectedEntity.GetComponent<RenderingComponent>();
                UI::DrawSwitch("Visible", &comp.visible);
                UI::DrawSwitch("Cast Shadow", &comp.castShadow);
                UI::DrawSwitch("Receive Shadow", &comp.receiveShadow);
                UI::DrawSwitch("Contribute GI", &comp.contributeGI);
                UI::DrawSwitch("Receive GI", &comp.receiveGI);

                const char *mobilityLabels[] = { "Static", "Movable" };
                int mobilityIdx = static_cast<int>(comp.mobility);
                if (UI::DrawComboBox("Mobility", mobilityLabels, IM_ARRAYSIZE(mobilityLabels), &mobilityIdx))
                {
                    comp.mobility = static_cast<EntityMobility>(std::clamp(mobilityIdx, 0, 1));
                    if (m_Scene) m_Scene->SetDirtyFlag(true);
                }
            }, false); // false: not allowed to remove the component
        });

        registry.Register(CompType_NetworkIdentity, "NetworkIdentity", 30, [](InspectorContext &ctx)
        {
            Scene *m_Scene = ctx.scene;
            EditorLayer *m_EditorLayer = ctx.editorLayer;
            Entity selectedEntity = ctx.entity;
            AssetManager *assetManager = ctx.assetManager;
            Project *project = m_EditorLayer ? m_EditorLayer->GetActiveProject().get() : nullptr;
            (void)m_Scene; (void)m_EditorLayer; (void)selectedEntity; (void)assetManager; (void)project;

            ctx.RenderComponent<NetworkIdentityComponent>("Network Identity", [&]()
            {
                auto &comp = selectedEntity.GetComponent<NetworkIdentityComponent>();

                // Prefab / Template Identifier
                UI::DrawTextControl("Prefab", comp.prefab, "Prefab name...", [&]()
                {
                    if (ImGui::BeginDragDropTarget())
                    {
                        if (const ImGuiPayload *payload = ImGui::AcceptDragDropPayload(DND_PAYLOAD_CONTENT_BROWSER_ITEM))
                        {
                            if (payload->DataSize == sizeof(AssetHandle))
                            {
                                AssetHandle handle = *static_cast<const AssetHandle *>(payload->Data);
                                AssetMetaData metadata = assetManager->GetMetaData(handle);
                                if (metadata.type == AssetType::Prefab)
                                {
                                    comp.prefab = metadata.filepath.stem().string();
                                }
                            }
                        }
                        ImGui::EndDragDropTarget();
                    }
                });

                UI::DrawSwitch("Is Local", &comp.isLocalPlayer);
                UI::DrawSwitch("Replicate", &comp.replicate);

                if (ImGui::CollapsingHeader("Replicated Components", ImGuiTreeNodeFlags_DefaultOpen))
                {
                    auto DrawCompMaskCheckbox = [ & ](const char *label, NetCompFlag flag)
                    {
                        bool enabled = (comp.syncComponentsMask & flag) != 0;
                        if (UI::DrawSwitch(label, &enabled))
                        {
                            if (enabled) comp.syncComponentsMask |= flag;
                            else comp.syncComponentsMask &= ~flag;
                            comp.MarkDirty(flag);
                        }
                    };

                    DrawCompMaskCheckbox("Point Light", NetComp_PointLight);
                    DrawCompMaskCheckbox("Directional Light", NetComp_DirectionalLight);
                    DrawCompMaskCheckbox("Spot Light", NetComp_SpotLight);
                    DrawCompMaskCheckbox("Sprite 2D", NetComp_Sprite2D);
                    DrawCompMaskCheckbox("Circle 2D", NetComp_Circle2D);
                    DrawCompMaskCheckbox("Text", NetComp_Text);
                    DrawCompMaskCheckbox("Static Mesh", NetComp_StaticMesh);
                    DrawCompMaskCheckbox("Audio Source", NetComp_AudioSource);
                    DrawCompMaskCheckbox("Rigidbody", NetComp_Rigidbody);
                    DrawCompMaskCheckbox("Camera", NetComp_Camera);
                    DrawCompMaskCheckbox("Character Controller", NetComp_CharacterController);

                    if (UI::Button("Sync Components to Clients", UI::ButtonVariant::Outline, UI::ButtonSize::Small, ImVec2(-1.0f, 22.0f), ICON_LC_REFRESH_CW))
                    {
                        comp.MarkDirty(comp.syncComponentsMask);
                    }
                }
            });
        });

        registry.Register(CompType_Prefab, "Prefab", 40, [](InspectorContext &ctx)
        {
            Scene *m_Scene = ctx.scene;
            EditorLayer *m_EditorLayer = ctx.editorLayer;
            Entity selectedEntity = ctx.entity;
            AssetManager *assetManager = ctx.assetManager;
            Project *project = m_EditorLayer ? m_EditorLayer->GetActiveProject().get() : nullptr;
            (void)m_Scene; (void)m_EditorLayer; (void)selectedEntity; (void)assetManager; (void)project;

            ctx.RenderComponent<PrefabComponent>("Prefab", [ & ]()
            {
                auto &c = selectedEntity.GetComponent<PrefabComponent>();
                const bool isPrefabValid = c.prefabHandle != AssetHandle(0);
                std::string prefabName = isPrefabValid ? assetManager->GetAssetDisplayName(c.prefabHandle) : "Drag Prefab Asset Here";

                UI::DrawButtonWithColumn("Prefab Asset", prefabName.c_str(), nullptr, [ & ]()
                {
                    if (ImGui::BeginDragDropTarget())
                    {
                        if (const ImGuiPayload *payload = ImGui::AcceptDragDropPayload(DND_PAYLOAD_CONTENT_BROWSER_ITEM))
                        {
                            if (payload->DataSize == sizeof(AssetHandle))
                            {
                                AssetHandle handle = *static_cast<const AssetHandle *>(payload->Data);
                                AssetMetaData metadata = assetManager->GetMetaData(handle);
                                if (metadata.type == AssetType::Prefab)
                                {
                                    c.prefabHandle = handle;
                                    SceneManager::SyncAllPrefabInstances(m_Scene, handle);
                                }
                            }
                        }
                        ImGui::EndDragDropTarget();
                    }

                    if (c.prefabHandle != AssetHandle(0))
                    {
                        ctx.DrawRevealAssetButton(c.prefabHandle, "##RevealPrefab");
                        ImGui::SameLine(0.0f, 4.0f);
                        if (UI::IconButton("##ClearPrefab", ICON_LC_X, UI::ButtonVariant::Outline, UI::ButtonSize::IconSm, "Clear Prefab"))
                        {
                            c.prefabHandle = AssetHandle(0);
                        }
                    }
                });

                if (UI::Button("Apply", UI::ButtonVariant::Primary, UI::ButtonSize::Small, ImVec2(0.0f, 22.0f), ICON_LC_CHECK))
                {
                    SceneManager::ApplyPrefabChanges(selectedEntity, m_Scene, m_EditorLayer ? m_EditorLayer->GetActiveProject().get() : nullptr);
                }
                if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort))
                {
                    ImGui::SetTooltip("Save local changes to .ixprefab file and sync all scene instances.");
                }

                ImGui::SameLine(0.0f, 4.0f);
                if (UI::Button("Revert", UI::ButtonVariant::Outline, UI::ButtonSize::Small, ImVec2(0.0f, 22.0f), ICON_LC_ROTATE_CCW))
                {
                    if (isPrefabValid)
                    {
                        SceneManager::SyncAllPrefabInstances(m_Scene, c.prefabHandle);
                    }
                }
                if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort))
                {
                    ImGui::SetTooltip("Discard local changes and reload from .ixprefab asset.");
                }

                ImGui::SameLine(0.0f, 4.0f);
                if (UI::Button("Unpack", UI::ButtonVariant::Outline, UI::ButtonSize::Small, ImVec2(0.0f, 22.0f), ICON_LC_UNLINK))
                {
                    Entity root = SceneManager::FindPrefabInstanceRoot(m_Scene, selectedEntity);
                    if (!root.IsValid())
                        root = selectedEntity;
                    if (SceneManager::UnpackPrefab(m_Scene, root))
                        if (ctx.scenePanel) ctx.scenePanel->SetSelectedEntity(selectedEntity);
                }
                if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort))
                {
                    ImGui::SetTooltip("Break link to prefab asset and turn entity into normal scene object.");
                }

                ImGui::SameLine(0.0f, 4.0f);
                if (UI::Button("Open", UI::ButtonVariant::Secondary, UI::ButtonSize::Small, ImVec2(0.0f, 22.0f), ICON_LC_EXTERNAL_LINK))
                {
                    if (isPrefabValid && m_EditorLayer)
                    {
                        m_EditorLayer->EnterPrefabIsolation(c.prefabHandle);
                    }
                }
                if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort))
                {
                    ImGui::SetTooltip("Open prefab asset in Isolation Mode editor.");
                }
            });
        });

        registry.Register(CompType_Widget, "Widget", 50, [](InspectorContext &ctx)
        {
            Scene *m_Scene = ctx.scene;
            EditorLayer *m_EditorLayer = ctx.editorLayer;
            Entity selectedEntity = ctx.entity;
            AssetManager *assetManager = ctx.assetManager;
            Project *project = m_EditorLayer ? m_EditorLayer->GetActiveProject().get() : nullptr;
            (void)m_Scene; (void)m_EditorLayer; (void)selectedEntity; (void)assetManager; (void)project;

            ctx.RenderComponent<WidgetComponent>("Widget", [ & ]()
            {
                auto &c = selectedEntity.GetComponent<WidgetComponent>();

                const bool isWidgetLoaded = c.widgetHandle != AssetHandle(0);
                std::string label = isWidgetLoaded ? assetManager->GetAssetDisplayName(c.widgetHandle) : "Drag Here";
                UI::DrawButtonWithColumn("Widget", label.c_str(), nullptr, [ & ]()
                {
                    if (ImGui::BeginDragDropTarget())
                    {
                        if (const ImGuiPayload *payload = ImGui::AcceptDragDropPayload(DND_PAYLOAD_CONTENT_BROWSER_ITEM))
                        {
                            LOG_ASSERT(payload->DataSize == sizeof(AssetHandle), "WRONG ITEM, that should be an asset handle");
                            AssetHandle handle = *static_cast<AssetHandle *>(payload->Data);
                            AssetMetaData metadata = assetManager->GetMetaData(handle);
                            if (metadata.type == AssetType::Widget || metadata.type == AssetType::RmlDocument)
                            {
                                c.widgetHandle = handle;
                                c.dirty = true;
                            }
                        }
                        ImGui::EndDragDropTarget();
                    }

                    if (isWidgetLoaded)
                    {
                        ctx.DrawRevealAssetButton(c.widgetHandle, "##RevealWidget");
                        ImGui::SameLine(0.0f, 4.0f);
                        if (UI::IconButton("##ClearWidget", ICON_LC_X, UI::ButtonVariant::Outline, UI::ButtonSize::IconSm, "Clear Widget"))
                        {
                            c.widgetHandle = AssetHandle(0);
                            c.dirty = true;
                        }
                    }
                });
            });
        });

    }
}
