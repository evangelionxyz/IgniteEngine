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
    void RegisterMeshComponentDrawers(InspectorComponentRegistry &registry)
    {
        registry.Register(CompType_StaticMesh, "StaticMesh", 160, [](InspectorContext &ctx)
        {
            Scene *m_Scene = ctx.scene;
            EditorLayer *m_EditorLayer = ctx.editorLayer;
            Entity selectedEntity = ctx.entity;
            AssetManager *assetManager = ctx.assetManager;
            Project *project = m_EditorLayer ? m_EditorLayer->GetActiveProject().get() : nullptr;
            (void)m_Scene; (void)m_EditorLayer; (void)selectedEntity; (void)assetManager; (void)project;

            ctx.RenderComponent<StaticMeshComponent>("Static Mesh", [ & ]()
            {
                auto &c = selectedEntity.GetComponent<StaticMeshComponent>();
                Ref<Project> project = assetManager->LockActiveProject();
ctx.DrawAssetSlotWithThumbnail("Static Mesh Asset", c.handle, "Drag Mesh Here",
                    ICON_LC_BOX, UI::Accent::Mesh,
                    [&](AssetHandle handle)
                    {
                        AssetMetaData metadata = assetManager->GetMetaData(handle);
                        if (metadata.type == AssetType::Mesh || metadata.type == AssetType::StaticMesh)
                        {
                            metadata.type = AssetType::StaticMesh;
                            assetManager->AssignMetaData(handle, metadata);
                            assetManager->UnloadAsset(handle);
                            c.handle = handle;
                            c.materialOverrides.clear();
                            if (selectedEntity.HasComponent<MeshColliderComponent>())
                            {
                                auto &mc = selectedEntity.GetComponent<MeshColliderComponent>();
                                mc.vertices.clear();
                                mc.indices.clear();
                                mc.dirty = true;
                            }
                        }
                    },
                    [&]()
                    {
                        c.handle = AssetHandle(0);
                        c.materialOverrides.clear();
                        if (selectedEntity.HasComponent<MeshColliderComponent>())
                        {
                            auto &mc = selectedEntity.GetComponent<MeshColliderComponent>();
                            mc.vertices.clear();
                            mc.indices.clear();
                            mc.dirty = true;
                        }
                    },
                    "Clear Static Mesh", "StaticMeshSlot");

                ImGui::AlignTextToFramePadding();
                ImGui::TextUnformatted("Forced LOD");
                ImGui::SameLine(UI::defColWidth);
                ImGui::SetNextItemWidth(-1.0f);
                ImGui::DragInt("##StaticMeshForcedLOD", &c.forcedLOD, 0.1f, -1, 7);
                if (ImGui::IsItemHovered())
                    ImGui::SetTooltip("-1 = Auto by screen size, 0..7 = Force specific LOD level");

                ImGui::AlignTextToFramePadding();
                ImGui::TextUnformatted("LOD Bias");
                ImGui::SameLine(UI::defColWidth);
                ImGui::SetNextItemWidth(-1.0f);
                ImGui::DragFloat("##StaticMeshLODBias", &c.lodBias, 0.05f, -4.0f, 4.0f);

                if (c.handle != AssetHandle(0))
                {
                    Ref<StaticMesh> sm = assetManager->GetAsset<StaticMesh>(c.handle);
                    if (sm)
                    {
                        if (ImGui::CollapsingHeader("Materials", ImGuiTreeNodeFlags_DefaultOpen))
                        {
                            const auto &instances = sm->GetMeshInstances();
                            for (size_t i = 0; i < instances.size(); ++i)
                            {
                                const auto &instance = instances[i];
                                std::string submeshName = instance->GetName();
                                if (submeshName.empty())
                                    submeshName = "Submesh " + std::to_string(i);

                                const AssetHandle matHandle = c.ResolveMaterialHandle(i, instance->GetMaterialAssetHandle());
                                const std::string slotId = std::format("StaticMat_{}", i);
                                ctx.DrawAssetSlotWithThumbnail(submeshName.c_str(), matHandle, "Default Material",
                                    ICON_LC_PALETTE, UI::Accent::Material,
                                    [&, i](AssetHandle handle)
                                    {
                                        AssetMetaData metadata = assetManager->GetMetaData(handle);
                                        if (metadata.type == AssetType::Material)
                                        {
                                            c.SetMaterialOverride(i, handle);
                                        }
                                    },
                                    [&, i]()
                                    {
                                        c.ClearMaterialOverride(i);
                                    },
                                    "Reset to Default Material", slotId.c_str());
                            }
                        }
                    }
                }
            });
        });

        registry.Register(CompType_SkeletalMesh, "SkeletalMesh", 170, [](InspectorContext &ctx)
        {
            Scene *m_Scene = ctx.scene;
            EditorLayer *m_EditorLayer = ctx.editorLayer;
            Entity selectedEntity = ctx.entity;
            AssetManager *assetManager = ctx.assetManager;
            Project *project = m_EditorLayer ? m_EditorLayer->GetActiveProject().get() : nullptr;
            (void)m_Scene; (void)m_EditorLayer; (void)selectedEntity; (void)assetManager; (void)project;

            ctx.RenderComponent<SkeletalMeshComponent>("Skeletal Mesh", [ & ]()
            {
                auto &c = selectedEntity.GetComponent<SkeletalMeshComponent>();
                Ref<Project> project = assetManager->LockActiveProject();
ctx.DrawAssetSlotWithThumbnail("Skeletal Mesh Asset", c.handle, "Drag Mesh Here",
                    ICON_LC_BOX, UI::Accent::Mesh,
                    [&](AssetHandle handle)
                    {
                        AssetMetaData metadata = assetManager->GetMetaData(handle);
                        if (metadata.type == AssetType::Mesh || metadata.type == AssetType::SkeletalMesh)
                        {
                            metadata.type = AssetType::SkeletalMesh;
                            assetManager->AssignMetaData(handle, metadata);
                            assetManager->UnloadAsset(handle);
                            c.handle = handle;
                            c.materialOverrides.clear();
                            if (selectedEntity.HasComponent<MeshColliderComponent>())
                            {
                                auto &mc = selectedEntity.GetComponent<MeshColliderComponent>();
                                mc.vertices.clear();
                                mc.indices.clear();
                                mc.dirty = true;
                            }
                        }
                    },
                    [&]()
                    {
                        c.handle = AssetHandle(0);
                        c.materialOverrides.clear();
                        if (selectedEntity.HasComponent<MeshColliderComponent>())
                        {
                            auto &mc = selectedEntity.GetComponent<MeshColliderComponent>();
                            mc.vertices.clear();
                            mc.indices.clear();
                            mc.dirty = true;
                        }
                    },
                    "Clear Skeletal Mesh", "SkelMeshSlot");

                if (c.handle != AssetHandle(0))
                {
                    Ref<SkeletalMesh> sm = assetManager->GetAsset<SkeletalMesh>(c.handle);
                    if (sm)
                    {
                        if (ImGui::CollapsingHeader("Materials", ImGuiTreeNodeFlags_DefaultOpen))
                        {
                            const auto &instances = sm->GetMeshInstances();
                            for (size_t i = 0; i < instances.size(); ++i)
                            {
                                const auto &instance = instances[i];
                                std::string submeshName = instance->GetName();
                                if (submeshName.empty())
                                    submeshName = "Submesh " + std::to_string(i);

                                const AssetHandle matHandle = c.ResolveMaterialHandle(i, instance->GetMaterialAssetHandle());
                                const std::string slotId = std::format("SkelMat_{}", i);
                                ctx.DrawAssetSlotWithThumbnail(submeshName.c_str(), matHandle, "Default Material",
                                    ICON_LC_PALETTE, UI::Accent::Material,
                                    [&, i](AssetHandle handle)
                                    {
                                        AssetMetaData metadata = assetManager->GetMetaData(handle);
                                        if (metadata.type == AssetType::Material)
                                        {
                                            c.SetMaterialOverride(i, handle);
                                        }
                                    },
                                    [&, i]()
                                    {
                                        c.ClearMaterialOverride(i);
                                    },
                                    "Reset to Default Material", slotId.c_str());
                            }
                        }

                        // Animator
                        bool isAnimatorLoaded = c.runtimeAnimatorHandle != AssetHandle(0);
                        std::string buttonLabel = isAnimatorLoaded ? assetManager->GetAssetDisplayName(c.runtimeAnimatorHandle) : "Drag Here";
                        UI::DrawButtonWithColumn("Animator", buttonLabel.c_str(), nullptr, [ & ]()
                        {
                            if (ImGui::BeginDragDropTarget())
                            {
                                if (const ImGuiPayload *payload = ImGui::AcceptDragDropPayload(DND_PAYLOAD_CONTENT_BROWSER_ITEM))
                                {
                                    LOG_ASSERT(payload->DataSize == sizeof(AssetHandle), "WRONG ITEM, that should be an asset handle");
                                    AssetHandle handle = *static_cast<AssetHandle *>(payload->Data);
                                    AssetMetaData metadata = assetManager->GetMetaData(handle);

                                    if (metadata.type == AssetType::AnimatorController)
                                    {
                                        metadata.type = AssetType::AnimatorController;
                                        assetManager->AssignMetaData(handle, metadata);
                                        assetManager->UnloadAsset(handle);
                                        sm->SetAnimator(handle);
                                        c.runtimeAnimatorHandle = handle;
                                        c.currentStateName.clear();
                                        c.stateElapsed = 0.0f;
                                        c.stateNormalized = 0.0f;
                                        c.runtimeParams.clear();
                                    }
                                }

                                ImGui::EndDragDropTarget();
                            }

                            if (isAnimatorLoaded)
                            {
                                ctx.DrawRevealAssetButton(c.runtimeAnimatorHandle, "##RevealAnimator");
                                ImGui::SameLine(0.0f, 4.0f);
                                if (UI::IconButton("##ClearAnimator", ICON_LC_X, UI::ButtonVariant::Outline, UI::ButtonSize::IconSm, "Clear Animator"))
                                {
                                    sm->SetAnimator(AssetHandle(0)); // reset animator
                                    c.runtimeAnimatorHandle = AssetHandle(0);
                                    c.currentStateName.clear();
                                    c.stateElapsed = 0.0f;
                                    c.stateNormalized = 0.0f;
                                    c.runtimeParams.clear();

                                    isAnimatorLoaded = false;
                                }
                            }
                        });

                        if (isAnimatorLoaded)
                        {
                            if (UI::DrawSwitch("Unique", &c.uniqueAnimator))
                            {
                                c.currentStateName.clear();
                                c.stateElapsed = 0.0f;
                                c.stateNormalized = 0.0f;
                                c.runtimeParams.clear();
                            }
                        }

                        // SOCKET SYSTEM
                        // Render Socket Attachments UI
                        if (sm->GetSkeletonHandle() != AssetHandle(0))
                        {
                            Ref<Skeleton> skeleton = assetManager->GetAsset<Skeleton>(sm->GetSkeletonHandle());
                            if (skeleton && !skeleton->sockets.empty())
                            {
                                if (ImGui::CollapsingHeader("Socket Attachments", ImGuiTreeNodeFlags_DefaultOpen))
                                {
                                    for (const JointSocket &socket : skeleton->sockets)
                                    {
                                        AssetHandle attachedMeshHandle = AssetHandle(0);
                                        auto it = c.socketAttachments.find(socket.name);
                                        if (it != c.socketAttachments.end())
                                        {
                                            attachedMeshHandle = it->second;
                                        }

                                        bool isAttached = attachedMeshHandle != AssetHandle(0);
                                        const std::string socketMeshLabel = assetManager->GetAssetDisplayName(attachedMeshHandle);

                                        UI::DrawButtonWithColumn(socket.name.c_str(), socketMeshLabel.c_str(), nullptr, [ &, socketName = socket.name ]()
                                        {
                                            if (ImGui::BeginDragDropTarget())
                                            {
                                                if (const ImGuiPayload *payload = ImGui::AcceptDragDropPayload(DND_PAYLOAD_CONTENT_BROWSER_ITEM))
                                                {
                                                    LOG_ASSERT(payload->DataSize == sizeof(AssetHandle), "WRONG ITEM, that should be an asset handle");
                                                    AssetHandle handle = *static_cast<AssetHandle *>(payload->Data);
                                                    AssetMetaData metadata = assetManager->GetMetaData(handle);

                                                    if (metadata.type == AssetType::Mesh)
                                                    {
                                                        SkeletalMeshComponent before = c;
                                                        c.socketAttachments[socketName] = handle;
                                                        CommandManager::AddCommand(CreateScope<ComponentPropertyCommand<SkeletalMeshComponent>>(m_Scene, selectedEntity.GetUUID(), before, c));
                                                    }
                                                }
                                                ImGui::EndDragDropTarget();
                                            }

                                            if (isAttached)
                                            {
                                                const std::string revealSockId = std::format("##RevealSocket_{}", socketName);
                                                ctx.DrawRevealAssetButton(attachedMeshHandle, revealSockId.c_str());
                                                ImGui::SameLine(0.0f, 4.0f);
                                                const std::string clearSockId = std::format("##ClearSocket_{}", socketName);
                                                if (UI::IconButton(clearSockId.c_str(), ICON_LC_X, UI::ButtonVariant::Outline, UI::ButtonSize::IconSm, "Clear Socket Mesh"))
                                                {
                                                    SkeletalMeshComponent before = c;
                                                    c.socketAttachments.erase(socketName);
                                                    CommandManager::AddCommand(CreateScope<ComponentPropertyCommand<SkeletalMeshComponent>>(m_Scene, selectedEntity.GetUUID(), before, c));
                                                }
                                            }
                                        });
                                    }
                                }
                            }
                        }
                    }
                }

                if (ImGui::TreeNodeEx("Root Motion & Foot IK"))
                {
                    UI::DrawSwitch("Route Root Motion To Physics", &c.usePhysicsRootMotion);
                    UI::DrawSwitch("Enable Terrain Foot IK", &c.footIK.enabled);
                    if (c.footIK.enabled)
                    {
                        UI::DrawFloatControl("IK Weight", &c.footIK.weight, 0.02f, 0.0f, 1.0f);
                        UI::DrawFloatControl("Foot Offset", &c.footIK.footHeightOffset, 0.005f, -0.5f, 0.5f);
                        UI::DrawFloatControl("Raycast Distance", &c.footIK.raycastDistance, 0.05f, 0.1f, 5.0f);
                        UI::DrawIntControl("Left Hip Joint", &c.footIK.leftHipJoint, 1, -1, 255);
                        UI::DrawIntControl("Left Knee Joint", &c.footIK.leftKneeJoint, 1, -1, 255);
                        UI::DrawIntControl("Left Foot Joint", &c.footIK.leftFootJoint, 1, -1, 255);
                        UI::DrawIntControl("Right Hip Joint", &c.footIK.rightHipJoint, 1, -1, 255);
                        UI::DrawIntControl("Right Knee Joint", &c.footIK.rightKneeJoint, 1, -1, 255);
                        UI::DrawIntControl("Right Foot Joint", &c.footIK.rightFootJoint, 1, -1, 255);
                    }
                    ImGui::TreePop();
                }
            });
        });

    }
}
