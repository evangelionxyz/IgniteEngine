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
    void RegisterPhysicsComponentDrawers(InspectorComponentRegistry &registry)
    {
        registry.Register(CompType_Rigidbody2D, "Rigidbody2D", 190, [](InspectorContext &ctx)
        {
            Scene *m_Scene = ctx.scene;
            EditorLayer *m_EditorLayer = ctx.editorLayer;
            Entity selectedEntity = ctx.entity;
            AssetManager *assetManager = ctx.assetManager;
            Project *project = m_EditorLayer ? m_EditorLayer->GetActiveProject().get() : nullptr;
            (void)m_Scene; (void)m_EditorLayer; (void)selectedEntity; (void)assetManager; (void)project;

            ctx.RenderComponent<Rigidbody2DComponent>("Rigid Body 2D", [ & ]()
            {
                auto &c = selectedEntity.GetComponent<Rigidbody2DComponent>();

                static std::array<const char *, 3> bodyTypeStr = { "Static", "Kinematic", "Dynamic" };
                int bodyTypeIndex = static_cast<int>(c.bodyType);
                if (UI::DrawComboBox("Body Type", bodyTypeStr.data(), static_cast<int>(bodyTypeStr.size()), &bodyTypeIndex))
                {
                    c.bodyType = static_cast<physics::BodyType>(bodyTypeIndex);
                }

                UI::DrawVec2Control("Linear Vel", c.linearVelocity, 0.025f);
                UI::DrawFloatControl("Angular Vel", &c.angularVelocity, 0.025f, FLT_MIN, FLT_MAX);
                UI::DrawFloatControl("Gravity", &c.gravityScale, 0.025f, FLT_MIN, FLT_MAX);
                UI::DrawFloatControl("Linear Damping", &c.linearDamping, 0.025f, 0.0f, FLT_MAX);
                UI::DrawFloatControl("Angular Damping", &c.angularDamping, 0.025f, 0.0f, FLT_MAX);
                UI::DrawSwitch("Awake", &c.isAwake);
                UI::DrawSwitch("Enabled", &c.isEnabled);
                UI::DrawSwitch("Enable Sleeping", &c.enableSleeping);
                UI::DrawSwitch("Fixed Rotation", &c.fixedRotation);

                if (!c.fixedRotation)
                {
                    UI::DrawSwitch("Fast Rotation", &c.allowFastRotation);
                }
            });
        });

        registry.Register(CompType_BoxCollider2D, "BoxCollider2D", 200, [](InspectorContext &ctx)
        {
            Scene *m_Scene = ctx.scene;
            EditorLayer *m_EditorLayer = ctx.editorLayer;
            Entity selectedEntity = ctx.entity;
            AssetManager *assetManager = ctx.assetManager;
            Project *project = m_EditorLayer ? m_EditorLayer->GetActiveProject().get() : nullptr;
            (void)m_Scene; (void)m_EditorLayer; (void)selectedEntity; (void)assetManager; (void)project;

            ctx.RenderComponent<BoxCollider2DComponent>("Box Collider 2D", [ & ]()
            {
                auto &c = selectedEntity.GetComponent<BoxCollider2DComponent>();
                c.dirty = UI::DrawVec2Control("Size", c.size, 0.025f, 1.0f);
                c.dirty |= UI::DrawVec2Control("Offset", c.offset, 0.025f);
                c.dirty |= UI::DrawFloatControl("Restitution", &c.restitution, 0.025f, 0.0f, FLT_MAX);
                c.dirty |= UI::DrawFloatControl("Friction", &c.friction, 0.025f, 0.0f, FLT_MAX);
                c.dirty |= UI::DrawFloatControl("Density", &c.density, 0.025f);
                c.dirty |= UI::DrawSwitch("Is Sensor", &c.isSensor);
            });
        });

        registry.Register(CompType_CircleCollider2D, "CircleCollider2D", 210, [](InspectorContext &ctx)
        {
            Scene *m_Scene = ctx.scene;
            EditorLayer *m_EditorLayer = ctx.editorLayer;
            Entity selectedEntity = ctx.entity;
            AssetManager *assetManager = ctx.assetManager;
            Project *project = m_EditorLayer ? m_EditorLayer->GetActiveProject().get() : nullptr;
            (void)m_Scene; (void)m_EditorLayer; (void)selectedEntity; (void)assetManager; (void)project;

            ctx.RenderComponent<CircleCollider2DComponent>("Circle Collider 2D", [ & ]()
            {
                auto &cc = selectedEntity.GetComponent<CircleCollider2DComponent>();
                cc.dirty = UI::DrawVec2Control("Center", cc.center, 0.025f);
                cc.dirty |= UI::DrawFloatControl("Radius", &cc.radius, 0.025f, 0.0f, FLT_MAX);
                cc.dirty |= UI::DrawFloatControl("Restitution", &cc.restitution, 0.025f, 0.0f, FLT_MAX);
                cc.dirty |= UI::DrawFloatControl("Friction", &cc.friction, 0.025f, 0.0f, FLT_MAX);
                cc.dirty |= UI::DrawFloatControl("Density", &cc.density, 0.025f);
                cc.dirty |= UI::DrawSwitch("Is Sensor", &cc.isSensor);
            });
        });

        registry.Register(CompType_Rigidbody, "Rigidbody", 220, [](InspectorContext &ctx)
        {
            Scene *m_Scene = ctx.scene;
            EditorLayer *m_EditorLayer = ctx.editorLayer;
            Entity selectedEntity = ctx.entity;
            AssetManager *assetManager = ctx.assetManager;
            Project *project = m_EditorLayer ? m_EditorLayer->GetActiveProject().get() : nullptr;
            (void)m_Scene; (void)m_EditorLayer; (void)selectedEntity; (void)assetManager; (void)project;

            ctx.RenderComponent<RigidbodyComponent>("Rigid Body", [ & ]()
            {
                auto &c = selectedEntity.GetComponent<RigidbodyComponent>();

                static std::array<const char *, 3> bodyTypeLabels = { "Static", "Kinematic", "Dynamic" };
                static std::array<const char *, 2> motionTypeLabels = { "Discrete", "LinearCast" };

                if (ImGui::TreeNodeEx("Physics Properties", ImGuiTreeNodeFlags_DefaultOpen))
                {
                    int bodyTypeIndex = static_cast<int>(c.bodyType);
                    if (UI::DrawComboBox("Body Type", bodyTypeLabels.data(), static_cast<int>(bodyTypeLabels.size()), &bodyTypeIndex))
                    {
                        c.bodyType = static_cast<physics::BodyType>(bodyTypeIndex);
                        c.dirty = true;
                    }

                    int motionTypeIndex = static_cast<int>(c.motionQuality);
                    if (UI::DrawComboBox("Motion Quality", motionTypeLabels.data(), static_cast<int>(motionTypeLabels.size()), &motionTypeIndex))
                    {
                        c.motionQuality = static_cast<physics::MotionQuality>(motionTypeIndex);
                        c.dirty = true;
                    }

                    if (auto assetManager = AssetManager::GetInstance())
                    {
                        if (auto project = assetManager->LockActiveProject())
                        {
                            const auto &physSettings = project->GetInfo().physicsSettings;
                            std::vector<const char *> layerLabels;
                            layerLabels.reserve(physSettings.layerCount);
                            for (uint32_t i = 0; i < physSettings.layerCount; ++i)
                            {
                                layerLabels.push_back(physSettings.layerNames[i].c_str());
                            }

                            int layerIndex = static_cast<int>(c.layer);
                            if (layerIndex >= static_cast<int>(physSettings.layerCount))
                            {
                                layerIndex = 0;
                            }

                            if (UI::DrawComboBox("Physics Layer", layerLabels.data(), static_cast<int>(layerLabels.size()), &layerIndex))
                            {
                                c.layer = static_cast<uint32_t>(layerIndex);
                                c.dirty = true;
                            }
                        }
                    }

                    c.dirty |= UI::DrawFloatControl("Gravity Factor", &c.gravityFactor, 0.0025f, FLT_MIN, FLT_MAX, 1.0f);
                    c.dirty |= UI::DrawFloatControl("Mass", &c.mass, 0.0025f, FLT_MIN, FLT_MAX, 1.0f);
                    c.dirty |= UI::DrawFloatControl("Friction", &c.friction, 0.025f);
                    c.dirty |= UI::DrawFloatControl("Restitution", &c.restitution, 0.025f);

                    ImGui::TreePop();
                }

                if (ImGui::TreeNodeEx("Velocities", ImGuiTreeNodeFlags_DefaultOpen))
                {
                    c.dirty |= UI::DrawVec3Control("Linear Velocity", c.linearVelocity, 0.025f);
                    c.dirty |= UI::DrawVec3Control("Angular Velocity", c.angularVelocity, 0.025f);
                    c.dirty |= UI::DrawFloatControl("Max Linear Velocity", &c.maxLinearVelocity, 0.025f, 0.0f, FLT_MAX);
                    c.dirty |= UI::DrawFloatControl("Max Angular Velocity", &c.maxAngularVelocity, 0.025f, 0.0f, FLT_MAX);

                    if (ImGui::TreeNodeEx("Damping", ImGuiTreeNodeFlags_DefaultOpen))
                    {
                        c.dirty |= UI::DrawFloatControl("Linear Damping", &c.linearDamping, 0.0025f, 0.0f, FLT_MAX);
                        c.dirty |= UI::DrawFloatControl("Angular Damping", &c.angularDamping, 0.0025f, 0.0f, FLT_MAX);
                        ImGui::TreePop();
                    }

                    ImGui::TreePop();
                }

                if (ImGui::TreeNodeEx("Constraints"))
                {
                    c.dirty |= UI::DrawCheckbox3("Translation Lock XYZ", &c.moveX, &c.moveY, &c.moveZ);
                    c.dirty |= UI::DrawCheckbox3("Rotation Lock XYZ", &c.rotateX, &c.rotateY, &c.rotateZ);

                    ImGui::TreePop();
                }

                c.dirty |= UI::DrawSwitch("Is Sensor", &c.isSensor);
                c.dirty |= UI::DrawSwitch("Use Gravity", &c.useGravity);
                c.dirty |= UI::DrawSwitch("Allow sleeping", &c.allowSleeping);
                c.dirty |= UI::DrawSwitch("Retain Acceleration", &c.retainAcceleration);
                c.dirty |= UI::DrawSwitch("Apply Gyroscopic Force", &c.applyGyroscopicForce);
            });
        });

        registry.Register(CompType_BoxCollider, "BoxCollider", 230, [](InspectorContext &ctx)
        {
            Scene *m_Scene = ctx.scene;
            EditorLayer *m_EditorLayer = ctx.editorLayer;
            Entity selectedEntity = ctx.entity;
            AssetManager *assetManager = ctx.assetManager;
            Project *project = m_EditorLayer ? m_EditorLayer->GetActiveProject().get() : nullptr;
            (void)m_Scene; (void)m_EditorLayer; (void)selectedEntity; (void)assetManager; (void)project;

            ctx.RenderComponent<BoxColliderComponent>("Box Collider", [ & ]()
            {
                auto &c = selectedEntity.GetComponent<BoxColliderComponent>();
                c.dirty |= UI::DrawVec3Control("Center", c.center, 0.025f, 0.0f);
                c.dirty |= UI::DrawVec3Control("Scale", c.scale, 0.025f, 1.0f);
                if (ctx.scenePanel)
                {
                    const bool editing = ctx.scenePanel->IsEditingCollider(selectedEntity.GetUUID(), CompType_BoxCollider);
                    if (UI::Button(editing ? "Finish Editing Collider" : "Edit Collider Bounds",
                        editing ? UI::ButtonVariant::Primary : UI::ButtonVariant::Outline,
                        UI::ButtonSize::Small, ImVec2(-1.0f, 22.0f), ICON_LC_BOX))
                    {
                        ctx.scenePanel->SetColliderEditMode(selectedEntity.GetUUID(), CompType_BoxCollider);
                    }
                }
            });
        });

        registry.Register(CompType_SphereCollider, "SphereCollider", 240, [](InspectorContext &ctx)
        {
            Scene *m_Scene = ctx.scene;
            EditorLayer *m_EditorLayer = ctx.editorLayer;
            Entity selectedEntity = ctx.entity;
            AssetManager *assetManager = ctx.assetManager;
            Project *project = m_EditorLayer ? m_EditorLayer->GetActiveProject().get() : nullptr;
            (void)m_Scene; (void)m_EditorLayer; (void)selectedEntity; (void)assetManager; (void)project;

            ctx.RenderComponent<SphereColliderComponent>("Sphere Collider", [ & ]()
            {
                auto &c = selectedEntity.GetComponent<SphereColliderComponent>();
                c.dirty |= UI::DrawVec3Control("Center", c.center, 0.025f, 0.0f);
                c.dirty |= UI::DrawFloatControl("Radius", &c.radius, 0.025f, 0.01f, 10000.0f, 1.0f);
                if (ctx.scenePanel)
                {
                    const bool editing = ctx.scenePanel->IsEditingCollider(selectedEntity.GetUUID(), CompType_SphereCollider);
                    if (UI::Button(editing ? "Finish Editing Collider" : "Edit Collider Bounds",
                        editing ? UI::ButtonVariant::Primary : UI::ButtonVariant::Outline,
                        UI::ButtonSize::Small, ImVec2(-1.0f, 22.0f), ICON_LC_CIRCLE))
                    {
                        ctx.scenePanel->SetColliderEditMode(selectedEntity.GetUUID(), CompType_SphereCollider);
                    }
                }
            });
        });

        registry.Register(CompType_CapsuleCollider, "CapsuleCollider", 250, [](InspectorContext &ctx)
        {
            Scene *m_Scene = ctx.scene;
            EditorLayer *m_EditorLayer = ctx.editorLayer;
            Entity selectedEntity = ctx.entity;
            AssetManager *assetManager = ctx.assetManager;
            Project *project = m_EditorLayer ? m_EditorLayer->GetActiveProject().get() : nullptr;
            (void)m_Scene; (void)m_EditorLayer; (void)selectedEntity; (void)assetManager; (void)project;

            ctx.RenderComponent<CapsuleColliderComponent>("Capsule Collider", [ & ]()
            {
                auto &c = selectedEntity.GetComponent<CapsuleColliderComponent>();
                c.dirty |= UI::DrawVec3Control("Center", c.center, 0.025f, 0.0f);
                c.dirty |= UI::DrawFloatControl("Radius", &c.radius, 0.025f, 0.01f, 10000.0f, 1.0f);
                c.dirty |= UI::DrawFloatControl("Height", &c.height, 0.025f, 0.01f, 10000.0f, 1.0f);
                if (ctx.scenePanel)
                {
                    const bool editing = ctx.scenePanel->IsEditingCollider(selectedEntity.GetUUID(), CompType_CapsuleCollider);
                    if (UI::Button(editing ? "Finish Editing Collider" : "Edit Collider Bounds",
                        editing ? UI::ButtonVariant::Primary : UI::ButtonVariant::Outline,
                        UI::ButtonSize::Small, ImVec2(-1.0f, 22.0f), ICON_LC_PILL))
                    {
                        ctx.scenePanel->SetColliderEditMode(selectedEntity.GetUUID(), CompType_CapsuleCollider);
                    }
                }
            });
        });

        registry.Register(CompType_CharacterController, "CharacterController", 260, [](InspectorContext &ctx)
        {
            Scene *m_Scene = ctx.scene;
            EditorLayer *m_EditorLayer = ctx.editorLayer;
            Entity selectedEntity = ctx.entity;
            AssetManager *assetManager = ctx.assetManager;
            Project *project = m_EditorLayer ? m_EditorLayer->GetActiveProject().get() : nullptr;
            (void)m_Scene; (void)m_EditorLayer; (void)selectedEntity; (void)assetManager; (void)project;

            ctx.RenderComponent<CharacterControllerComponent>("Character Controller", [ & ]()
            {
                auto &c = selectedEntity.GetComponent<CharacterControllerComponent>();

                c.dirty |= UI::DrawVec3Control("Center", c.center, 0.025f, 0.0f);
                c.dirty |= UI::DrawFloatControl("Radius", &c.radius, 0.025f, 0.01f, 100.0f, 0.5f);
                c.dirty |= UI::DrawFloatControl("Height", &c.height, 0.025f, 0.01f, 100.0f, 2.0f);
                c.dirty |= UI::DrawFloatControl("Max Step Height", &c.maxStepHeight, 0.01f, 0.0f, 10.0f, 0.4f);
                c.dirty |= UI::DrawFloatControl("Max Slope Angle", &c.maxSlopeAngle, 0.5f, 0.0f, 90.0f, 45.0f);
                c.dirty |= UI::DrawFloatControl("Mass", &c.mass, 0.1f, 0.01f, 10000.0f, 80.0f);
                c.dirty |= UI::DrawFloatControl("Friction", &c.friction, 0.025f, 0.0f, 1.0f, 0.2f);
                c.dirty |= UI::DrawFloatControl("Gravity Factor", &c.gravityFactor, 0.025f, 0.0f, 10.0f, 1.0f);
                c.dirty |= UI::DrawVec3Control("Up Vector", c.up, 0.025f, 0.0f);
                c.dirty |= UI::DrawVec3Control("Linear Velocity", c.linearVelocity, 0.025f, 0.0f);

                if (auto charCtrl = c.character.lock())
                {
                    ImGui::Text("Ground State: %s", charCtrl->IsOnGround() ? "On Ground" : "In Air");
                }
            });
        });

        registry.Register(CompType_MeshCollider, "MeshCollider", 270, [](InspectorContext &ctx)
        {
            Scene *m_Scene = ctx.scene;
            EditorLayer *m_EditorLayer = ctx.editorLayer;
            Entity selectedEntity = ctx.entity;
            AssetManager *assetManager = ctx.assetManager;
            Project *project = m_EditorLayer ? m_EditorLayer->GetActiveProject().get() : nullptr;
            (void)m_Scene; (void)m_EditorLayer; (void)selectedEntity; (void)assetManager; (void)project;

            ctx.RenderComponent<MeshColliderComponent>("Mesh Collider", [ & ]()
            {
                auto &c = selectedEntity.GetComponent<MeshColliderComponent>();
                c.dirty |= UI::DrawVec3Control("Center", c.center, 0.025f, 0.0f);
                c.dirty |= UI::DrawSwitch("Convex", &c.convex);
                ImGui::Text("Vertices: %zu", c.vertices.size());
                ImGui::Text("Indices: %zu", c.indices.size());
                if (UI::Button("Rebuild From Mesh", UI::ButtonVariant::Outline, UI::ButtonSize::Small, ImVec2(0.0f, 22.0f), ICON_LC_REFRESH_CW))
                {
                    c.vertices.clear();
                    c.indices.clear();
                    if (selectedEntity.HasComponent<StaticMeshComponent>())
                    {
                        const auto &smc = selectedEntity.GetComponent<StaticMeshComponent>();
                        if (smc.handle != AssetHandle(0))
                        {
                            if (auto sm = assetManager->GetAsset<StaticMesh>(smc.handle))
                            {
                                sm->ExtractMeshData(c.vertices, c.indices);
                            }
                        }
                    }
                    else if (selectedEntity.HasComponent<SkeletalMeshComponent>())
                    {
                        const auto &skc = selectedEntity.GetComponent<SkeletalMeshComponent>();
                        if (skc.handle != AssetHandle(0))
                        {
                            if (auto skm = assetManager->GetAsset<SkeletalMesh>(skc.handle))
                            {
                                skm->ExtractMeshData(c.vertices, c.indices);
                            }
                        }
                    }
                    c.dirty = true;
                }
                ImGui::SameLine(0.0f, 4.0f);
                if (UI::Button("Clear Mesh Data", UI::ButtonVariant::Outline, UI::ButtonSize::Small, ImVec2(0.0f, 22.0f), ICON_LC_X))
                {
                    c.dirty = true;
                    c.vertices.clear();
                    c.indices.clear();
                }
            });
        });

        registry.Register(CompType_PlaneCollider, "PlaneCollider", 280, [](InspectorContext &ctx)
        {
            Scene *m_Scene = ctx.scene;
            EditorLayer *m_EditorLayer = ctx.editorLayer;
            Entity selectedEntity = ctx.entity;
            AssetManager *assetManager = ctx.assetManager;
            Project *project = m_EditorLayer ? m_EditorLayer->GetActiveProject().get() : nullptr;
            (void)m_Scene; (void)m_EditorLayer; (void)selectedEntity; (void)assetManager; (void)project;

            ctx.RenderComponent<PlaneColliderComponent>("Plane Collider", [ & ]()
            {
                auto &c = selectedEntity.GetComponent<PlaneColliderComponent>();
                c.dirty |= UI::DrawVec3Control("Scale", c.scale, 0.025f, 1.0f);
                if (ctx.scenePanel)
                {
                    const bool editing = ctx.scenePanel->IsEditingCollider(selectedEntity.GetUUID(), CompType_PlaneCollider);
                    if (UI::Button(editing ? "Finish Editing Collider" : "Edit Collider Bounds",
                        editing ? UI::ButtonVariant::Primary : UI::ButtonVariant::Outline,
                        UI::ButtonSize::Small, ImVec2(-1.0f, 22.0f), ICON_LC_LAYERS))
                    {
                        ctx.scenePanel->SetColliderEditMode(selectedEntity.GetUUID(), CompType_PlaneCollider);
                    }
                }
            });
        });

        registry.Register(CompType_HeightFieldCollider, "HeightFieldCollider", 290, [](InspectorContext &ctx)
        {
            Scene *m_Scene = ctx.scene;
            EditorLayer *m_EditorLayer = ctx.editorLayer;
            Entity selectedEntity = ctx.entity;
            AssetManager *assetManager = ctx.assetManager;
            Project *project = m_EditorLayer ? m_EditorLayer->GetActiveProject().get() : nullptr;
            (void)m_Scene; (void)m_EditorLayer; (void)selectedEntity; (void)assetManager; (void)project;

            ctx.RenderComponent<HeightFieldColliderComponent>("HeightField Collider", [ & ]()
            {
                auto &c = selectedEntity.GetComponent<HeightFieldColliderComponent>();
                c.dirty |= UI::DrawVec3Control("Center", c.center, 0.025f, 0.0f);
                c.dirty |= UI::DrawVec3Control("Scale", c.scale, 0.025f, 1.0f);
                ImGui::Text("Sample Count: %u", c.sampleCount);
                ImGui::Text("Heights Size: %zu", c.heights.size());
            });
        });

        registry.Register(CompType_PhysicsJoint, "PhysicsJoint", 300, [](InspectorContext &ctx)
        {
            Scene *m_Scene = ctx.scene;
            EditorLayer *m_EditorLayer = ctx.editorLayer;
            Entity selectedEntity = ctx.entity;
            AssetManager *assetManager = ctx.assetManager;
            Project *project = m_EditorLayer ? m_EditorLayer->GetActiveProject().get() : nullptr;
            (void)m_Scene; (void)m_EditorLayer; (void)selectedEntity; (void)assetManager; (void)project;

            ctx.RenderComponent<PhysicsJointComponent>("Physics Joint", [ & ]()
            {
                auto &c = selectedEntity.GetComponent<PhysicsJointComponent>();
                auto &d = c.desc;

                if (!selectedEntity.HasComponent<RigidbodyComponent>())
                {
                    ImGui::TextColored(ImVec4(1.0f, 0.75f, 0.2f, 1.0f), "Requires a Rigid Body component on this entity.");
                }

                // Connected Entity drag & drop field
                std::string connectedLabel = "World (Fixed)";
                if (c.connectedEntity != UUID(0))
                {
                    Entity targetEnt = SceneManager::GetEntity(m_Scene, c.connectedEntity);
                    if (targetEnt.IsValid())
                    {
                        connectedLabel = targetEnt.GetName();
                    }
                    else
                    {
                        connectedLabel = std::format("Missing ({})", static_cast<uint64_t>(c.connectedEntity));
                    }
                }

                UI::DrawButtonWithColumn("Connected Entity", connectedLabel.c_str(), nullptr, [ & ]()
                {
                    if (ImGui::BeginDragDropTarget())
                    {
                        if (const ImGuiPayload *payload = ImGui::AcceptDragDropPayload(DND_PAYLOAD_ENTITY_SOURCE_ITEM))
                        {
                            const UUID droppedUuid = *static_cast<const UUID *>(payload->Data);
                            if (droppedUuid != selectedEntity.GetUUID())
                            {
                                PhysicsJointComponent beforeSnap = c;
                                c.connectedEntity = droppedUuid;
                                c.dirty = true;
                                m_Scene->SetDirtyFlag(true);
                                if (!m_Scene->IsRunning())
                                {
                                    UUID entityUuid = selectedEntity.GetUUID();
                                    CommandManager::AddCommand(CreateScope<ComponentPropertyCommand<PhysicsJointComponent>>(m_Scene, entityUuid, beforeSnap, c));
                                }
                            }
                        }
                        ImGui::EndDragDropTarget();
                    }
                });

                if (c.connectedEntity != UUID(0))
                {
                    if (UI::Button("Clear Connected Entity", UI::ButtonVariant::Outline, UI::ButtonSize::Small, ImVec2(-1.0f, 22.0f), ICON_LC_UNLINK))
                    {
                        PhysicsJointComponent beforeSnap = c;
                        c.connectedEntity = UUID(0);
                        c.dirty = true;
                        m_Scene->SetDirtyFlag(true);
                        if (!m_Scene->IsRunning())
                        {
                            UUID entityUuid = selectedEntity.GetUUID();
                            CommandManager::AddCommand(CreateScope<ComponentPropertyCommand<PhysicsJointComponent>>(m_Scene, entityUuid, beforeSnap, c));
                        }
                    }
                }

                // Joint Type
                static std::array<const char *, 6> jointTypes = { "Fixed", "Distance", "Point", "Hinge", "Slider", "Cone" };
                int selectedType = static_cast<int>(d.type);
                if (UI::DrawComboBox("Joint Type", jointTypes.data(), static_cast<int>(jointTypes.size()), &selectedType))
                {
                    d.type = static_cast<physics::JointType>(selectedType);
                    c.dirty = true;
                }

                // Space
                static std::array<const char *, 2> jointSpaces = { "Local", "World" };
                int selectedSpace = static_cast<int>(d.space);
                if (UI::DrawComboBox("Space", jointSpaces.data(), static_cast<int>(jointSpaces.size()), &selectedSpace))
                {
                    d.space = static_cast<physics::JointSpace>(selectedSpace);
                    c.dirty = true;
                }

                c.dirty |= UI::DrawSwitch("Enabled", &d.enabled);
                c.dirty |= UI::DrawSwitch("Auto Configure Connected", &d.autoConfigureConnected);

                if (auto rtJoint = c.runtimeJoint.lock())
                {
                    if (rtJoint->IsBroken())
                    {
                        ImGui::TextColored(ImVec4(1.0f, 0.3f, 0.3f, 1.0f), "Status: Broken");
                    }
                }

                // Anchor & Axis A
                c.dirty |= UI::DrawVec3Control("Anchor A", d.localAnchorA, 0.025f, 0.0f);
                if (d.type == physics::JointType::Fixed || d.type == physics::JointType::Hinge || d.type == physics::JointType::Slider || d.type == physics::JointType::Cone)
                {
                    c.dirty |= UI::DrawVec3Control("Axis A", d.localAxisA, 0.025f, 0.0f);
                }
                if (d.type == physics::JointType::Fixed || d.type == physics::JointType::Hinge || d.type == physics::JointType::Slider)
                {
                    c.dirty |= UI::DrawVec3Control("Normal A", d.localNormalA, 0.025f, 0.0f);
                }

                // Anchor & Axis B
                if (!d.autoConfigureConnected || d.type == physics::JointType::Distance)
                {
                    c.dirty |= UI::DrawVec3Control("Anchor B", d.localAnchorB, 0.025f, 0.0f);
                }
                if (!d.autoConfigureConnected)
                {
                    if (d.type == physics::JointType::Fixed || d.type == physics::JointType::Hinge || d.type == physics::JointType::Slider || d.type == physics::JointType::Cone)
                    {
                        c.dirty |= UI::DrawVec3Control("Axis B", d.localAxisB, 0.025f, 0.0f);
                    }
                    if (d.type == physics::JointType::Fixed || d.type == physics::JointType::Hinge || d.type == physics::JointType::Slider)
                    {
                        c.dirty |= UI::DrawVec3Control("Normal B", d.localNormalB, 0.025f, 0.0f);
                    }
                }

                // Type-specific parameters
                if (d.type == physics::JointType::Distance)
                {
                    ImGui::SeparatorText("Distance Settings");
                    c.dirty |= UI::DrawFloatControl("Min Distance", &d.minDistance, 0.025f, 0.0f, 10000.0f);
                    c.dirty |= UI::DrawFloatControl("Max Distance (-1 = Auto)", &d.maxDistance, 0.025f, -1.0f, 10000.0f, -1.0f);
                    c.dirty |= UI::DrawSwitch("Enable Spring", &d.enableSpring);
                    ImGui::BeginDisabled(!d.enableSpring);
                    {
                        c.dirty |= UI::DrawFloatControl("Spring Frequency (Hz)", &d.springFrequency, 0.05f, 0.0f, 100.0f, 2.0f);
                        c.dirty |= UI::DrawFloatControl("Spring Damping", &d.springDamping, 0.025f, 0.0f, 50.0f, 0.5f);
                    }
                    ImGui::EndDisabled();
                }
                else if (d.type == physics::JointType::Hinge)
                {
                    ImGui::SeparatorText("Hinge Limits & Spring");

                    c.dirty |= UI::DrawSwitch("Enable Limits", &d.enableLimits);
                    ImGui::BeginDisabled(!d.enableLimits);
                    {
                        c.dirty |= UI::DrawFloatControl("Min Angle (deg)", &d.limitsMin, 0.5f, -180.0f, 0.0f, -45.0f);
                        c.dirty |= UI::DrawFloatControl("Max Angle (deg)", &d.limitsMax, 0.5f, 0.0f, 180.0f, 45.0f);
                    }
                    ImGui::EndDisabled();

                    c.dirty |= UI::DrawSwitch("Enable Spring", &d.enableSpring);
                    ImGui::BeginDisabled(!d.enableSpring);
                    {
                        c.dirty |= UI::DrawFloatControl("Spring Frequency (Hz)", &d.springFrequency, 0.05f, 0.0f, 100.0f, 2.0f);
                        c.dirty |= UI::DrawFloatControl("Spring Damping", &d.springDamping, 0.025f, 0.0f, 50.0f, 0.5f);
                    }
                    ImGui::EndDisabled();
                    c.dirty |= UI::DrawFloatControl("Max Friction Torque", &d.maxFriction, 0.1f, 0.0f, 100000.0f);

                    ImGui::SeparatorText("Hinge Motor");
                    static std::array<const char *, 3> motorStates = { "Off", "Velocity", "Position" };
                    int selectedMotor = static_cast<int>(d.motorState);
                    if (UI::DrawComboBox("Motor Mode", motorStates.data(), static_cast<int>(motorStates.size()), &selectedMotor))
                    {
                        d.motorState = static_cast<physics::JointMotorState>(selectedMotor);
                        c.dirty = true;
                    }
                    if (d.motorState == physics::JointMotorState::Velocity)
                    {
                        c.dirty |= UI::DrawFloatControl("Target Velocity (deg/s)", &d.motorTargetVelocity, 1.0f, -10000.0f, 10000.0f);
                    }
                    else if (d.motorState == physics::JointMotorState::Position)
                    {
                        c.dirty |= UI::DrawFloatControl("Target Angle (deg)", &d.motorTargetPosition, 0.5f, -180.0f, 180.0f);
                        c.dirty |= UI::DrawFloatControl("Motor Frequency (Hz)", &d.motorFrequency, 0.05f, 0.0f, 100.0f, 2.0f);
                        c.dirty |= UI::DrawFloatControl("Motor Damping", &d.motorDamping, 0.025f, 0.0f, 50.0f, 1.0f);
                    }
                    if (d.motorState != physics::JointMotorState::Off)
                    {
                        c.dirty |= UI::DrawFloatControl("Max Motor Torque", &d.maxMotorForce, 1.0f, 0.0f, 1000000.0f, 1000.0f);
                    }
                }
                else if (d.type == physics::JointType::Slider)
                {
                    ImGui::SeparatorText("Slider Limits & Spring");

                    c.dirty |= UI::DrawSwitch("Enable Limits", &d.enableLimits);
                    ImGui::BeginDisabled(!d.enableLimits);
                    {
                        c.dirty |= UI::DrawFloatControl("Min Limit (m)", &d.limitsMin, 0.05f, -10000.0f, 0.0f, -1.0f);
                        c.dirty |= UI::DrawFloatControl("Max Limit (m)", &d.limitsMax, 0.05f, 0.0f, 10000.0f, 1.0f);
                    }
                    ImGui::EndDisabled();

                    c.dirty |= UI::DrawSwitch("Enable Spring", &d.enableSpring);
                    ImGui::BeginDisabled(!d.enableSpring);
                    {
                        c.dirty |= UI::DrawFloatControl("Spring Frequency (Hz)", &d.springFrequency, 0.05f, 0.0f, 100.0f, 2.0f);
                        c.dirty |= UI::DrawFloatControl("Spring Damping", &d.springDamping, 0.025f, 0.0f, 50.0f, 0.5f);
                    }
                    ImGui::EndDisabled();

                    c.dirty |= UI::DrawFloatControl("Max Friction Force", &d.maxFriction, 0.1f, 0.0f, 100000.0f);

                    ImGui::SeparatorText("Slider Motor");
                    static std::array<const char *, 3> motorStates = { "Off", "Velocity", "Position" };
                    int selectedMotor = static_cast<int>(d.motorState);
                    if (UI::DrawComboBox("Motor Mode", motorStates.data(), static_cast<int>(motorStates.size()), &selectedMotor))
                    {
                        d.motorState = static_cast<physics::JointMotorState>(selectedMotor);
                        c.dirty = true;
                    }
                    if (d.motorState == physics::JointMotorState::Velocity)
                    {
                        c.dirty |= UI::DrawFloatControl("Target Velocity (m/s)", &d.motorTargetVelocity, 0.1f, -10000.0f, 10000.0f);
                    }
                    else if (d.motorState == physics::JointMotorState::Position)
                    {
                        c.dirty |= UI::DrawFloatControl("Target Position (m)", &d.motorTargetPosition, 0.05f, -10000.0f, 10000.0f);
                        c.dirty |= UI::DrawFloatControl("Motor Frequency (Hz)", &d.motorFrequency, 0.05f, 0.0f, 100.0f, 2.0f);
                        c.dirty |= UI::DrawFloatControl("Motor Damping", &d.motorDamping, 0.025f, 0.0f, 50.0f, 1.0f);
                    }
                    if (d.motorState != physics::JointMotorState::Off)
                    {
                        c.dirty |= UI::DrawFloatControl("Max Motor Force", &d.maxMotorForce, 1.0f, 0.0f, 1000000.0f, 1000.0f);
                    }
                }
                else if (d.type == physics::JointType::Cone)
                {
                    ImGui::SeparatorText("Cone Settings");
                    c.dirty |= UI::DrawFloatControl("Half Cone Angle (deg)", &d.halfConeAngle, 0.5f, 0.0f, 180.0f, 45.0f);
                }

                ImGui::SeparatorText("Breaking Thresholds");
                c.dirty |= UI::DrawFloatControl("Break Force (0 = Unbreakable)", &d.breakForce, 1.0f, 0.0f, 10000000.0f);
                c.dirty |= UI::DrawFloatControl("Break Torque (0 = Unbreakable)", &d.breakTorque, 1.0f, 0.0f, 10000000.0f);
            });
        });

        registry.Register(CompType_Vehicle, "Vehicle", 305, [](InspectorContext &ctx)
        {
            Entity selectedEntity = ctx.entity;
            ctx.RenderComponent<VehicleComponent>("Vehicle", [&]()
            {
                auto &c = selectedEntity.GetComponent<VehicleComponent>();
                UI::DrawSwitch("Enabled", &c.enabled);
                UI::DrawFloatControl("Max Engine Torque", &c.desc.maxEngineTorque, 10.0f, 10.0f, 10000.0f);
                UI::DrawFloatControl("Max RPM", &c.desc.maxRPM, 50.0f, 1500.0f, 15000.0f);
                UI::DrawFloatControl("Differential Ratio", &c.desc.differentialRatio, 0.05f, 0.5f, 10.0f);
                UI::DrawFloatControl("Max Pitch/Roll (deg)", &c.desc.maxPitchRollAngle, 1.0f, 5.0f, 89.0f);
                ImGui::SeparatorText("Driver Input");
                UI::DrawFloatControl("Throttle", &c.input.forward, 0.02f, -1.0f, 1.0f);
                UI::DrawFloatControl("Steering", &c.input.right, 0.02f, -1.0f, 1.0f);
                UI::DrawFloatControl("Brake", &c.input.brake, 0.02f, 0.0f, 1.0f);
                UI::DrawFloatControl("Handbrake", &c.input.handbrake, 0.02f, 0.0f, 1.0f);
                ImGui::Text("Speed: %.1f km/h | RPM: %.0f | Gear: %d", c.runtimeSpeedKmh, c.runtimeEngineRPM, c.runtimeGear);
                ImGui::Text("Wheels: %zu", c.desc.wheels.size());
            });
        });

        registry.Register(CompType_Ragdoll, "Ragdoll", 307, [](InspectorContext &ctx)
        {
            Entity selectedEntity = ctx.entity;
            ctx.RenderComponent<RagdollComponent>("Ragdoll", [&]()
            {
                auto &c = selectedEntity.GetComponent<RagdollComponent>();
                UI::DrawSwitch("Ragdoll Active", &c.active);
                UI::DrawFloatControl("Total Mass (kg)", &c.totalMass, 1.0f, 1.0f, 500.0f);
                UI::DrawFloatControl("Blend Weight", &c.blendWeight, 0.02f, 0.0f, 1.0f);
                const size_t activeBodies = c.runtimeRagdoll ? c.runtimeRagdoll->GetBodyCount() : 0;
                ImGui::Text("Configured Bones: %zu | Active Bodies: %zu", c.boneConfigs.size(), activeBodies);
            });
        });

    }
}
