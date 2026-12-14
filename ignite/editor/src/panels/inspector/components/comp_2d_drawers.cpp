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
    void Register2DComponentDrawers(InspectorComponentRegistry &registry)
    {
        registry.Register(CompType_Sprite2D, "Sprite2D", 120, [](InspectorContext &ctx)
        {
            Scene *m_Scene = ctx.scene;
            EditorLayer *m_EditorLayer = ctx.editorLayer;
            Entity selectedEntity = ctx.entity;
            AssetManager *assetManager = ctx.assetManager;
            Project *project = m_EditorLayer ? m_EditorLayer->GetActiveProject().get() : nullptr;
            (void)m_Scene; (void)m_EditorLayer; (void)selectedEntity; (void)assetManager; (void)project;

            ctx.RenderComponent<Sprite2DComponent>("Sprite 2D", [ & ]()
            {
                auto &c = selectedEntity.GetComponent<Sprite2DComponent>();

                auto &s_Sprite2DBefore = ctx.scratch->sprite2DBefore;

                // Material 2D
                bool isMat2dLoaded = c.materialHandle != AssetHandle(0);
                std::string mat2dLabel = isMat2dLoaded ? assetManager->GetAssetDisplayName(c.materialHandle) : "Drag Here";
                UI::DrawButtonWithColumn("Material", mat2dLabel.c_str(), nullptr, [ & ]()
                {
                    if (ImGui::BeginDragDropTarget())
                    {
                        if (const ImGuiPayload *payload = ImGui::AcceptDragDropPayload(DND_PAYLOAD_CONTENT_BROWSER_ITEM))
                        {
                            LOG_ASSERT(payload->DataSize == sizeof(AssetHandle), "WRONG ITEM, that should be an asset handle");
                            AssetHandle handle = *static_cast<AssetHandle *>(payload->Data);
                            AssetType type = assetManager->GetAssetType(handle);
                            if (type == AssetType::Material2D)
                            {
                                Sprite2DComponent before = c;
                                c.materialHandle = handle;
                                CommandManager::AddCommand(CreateScope<ComponentPropertyCommand<Sprite2DComponent>>(m_Scene, selectedEntity.GetUUID(), before, c));
                            }
                        }
                        ImGui::EndDragDropTarget();
                    }

                    if (isMat2dLoaded)
                    {
                        ctx.DrawRevealAssetButton(c.materialHandle, "##RevealMat2D");
                        ImGui::SameLine(0.0f, 4.0f);
                        if (UI::IconButton("##ClearMat2D", ICON_LC_X, UI::ButtonVariant::Outline, UI::ButtonSize::IconSm, "Clear Material 2D"))
                        {
                            Sprite2DComponent before = c;
                            c.materialHandle = AssetHandle(0);
                            CommandManager::AddCommand(CreateScope<ComponentPropertyCommand<Sprite2DComponent>>(m_Scene, selectedEntity.GetUUID(), before, c));
                        }
                    }
                });

                // Get material 2d
                Ref<Material2D> mat2d = nullptr;
                if (isMat2dLoaded)
                {
                    assetManager->GetAsset<Material2D>(c.materialHandle);
                }

                if (!isMat2dLoaded)
                {
                    // Texture on sprite 2d
                    const bool isTextureLoaded = c.handle != AssetHandle(0);
                    const std::string textureLabel = isTextureLoaded ? assetManager->GetAssetDisplayName(c.handle) : "Drag Here";
                    UI::DrawButtonWithColumn("Texture", textureLabel.c_str(), nullptr, [ & ]()
                    {
                        if (ImGui::BeginDragDropTarget())
                        {
                            if (const ImGuiPayload *payload = ImGui::AcceptDragDropPayload(DND_PAYLOAD_CONTENT_BROWSER_ITEM))
                            {
                                LOG_ASSERT(payload->DataSize == sizeof(AssetHandle), "WRONG ITEM, that should be an asset handle");
                                AssetHandle handle = *static_cast<AssetHandle *>(payload->Data);
                                AssetType type = assetManager->GetAssetType(handle);
                                if (type == AssetType::Texture)
                                {
                                    c.handle = handle;
                                }
                            }
                            else if (const ImGuiPayload *payload = ImGui::AcceptDragDropPayload(DND_PAYLOAD_SPRITE_SHEET_ITEM))
                            {
                                if (payload->Data && payload->DataSize == sizeof(SpriteSheetSpritePayload))
                                {
                                    auto dropped = *static_cast<const SpriteSheetSpritePayload *>(payload->Data);
                                    std::swap(dropped.uv0.y, dropped.uv1.y);

                                    Sprite2DComponent before = c;
                                    c.handle = dropped.textureHandle;
                                    c.uv0 = dropped.uv0;
                                    c.uv1 = dropped.uv1;
                                    c.materialHandle = AssetHandle(0);
                                    CommandManager::AddCommand(CreateScope<ComponentPropertyCommand<Sprite2DComponent>>(m_Scene, selectedEntity.GetUUID(), before, c));
                                }
                            }

                            ImGui::EndDragDropTarget();
                        }

                        if (isTextureLoaded)
                        {
                            ctx.DrawRevealAssetButton(c.handle, "##RevealTexture");
                            ImGui::SameLine(0.0f, 4.0f);
                            if (UI::IconButton("##ClearTexture", ICON_LC_X, UI::ButtonVariant::Outline, UI::ButtonSize::IconSm, "Clear Texture"))
                            {
                                c.handle = AssetHandle(0);
                            }
                        }
                    });

                    UI::State tilingState = UI::DrawVec2Control("Tiling", c.tilingFactor, 0.025f, 1.0f);
                    if (tilingState.isItemActivated)            s_Sprite2DBefore = c;
                    if (tilingState.isItemDeactivatedAfterEdit)
                        CommandManager::AddCommand(CreateScope<ComponentPropertyCommand<Sprite2DComponent>>(m_Scene,
                            selectedEntity.GetUUID(), s_Sprite2DBefore, c));

                    auto colorState = UI::DrawColorVec4("Color", c.color);
                    if (colorState.isItemActivated) s_Sprite2DBefore = c;
                    if (colorState.isItemDeactivatedAfterEdit)
                        CommandManager::AddCommand(CreateScope<ComponentPropertyCommand<Sprite2DComponent>>(m_Scene,
                            selectedEntity.GetUUID(), s_Sprite2DBefore, c));
                }

                UI::State uv0State = UI::DrawVec2Control("UV0", c.uv0, 0.001f);
                if (uv0State.isItemActivated)            s_Sprite2DBefore = c;
                if (uv0State.isItemDeactivatedAfterEdit)
                    CommandManager::AddCommand(CreateScope<ComponentPropertyCommand<Sprite2DComponent>>(m_Scene,
                        selectedEntity.GetUUID(), s_Sprite2DBefore, c));

                UI::State uv1State = UI::DrawVec2Control("UV1", c.uv1, 0.001f);
                if (uv1State.isItemActivated)            s_Sprite2DBefore = c;
                if (uv1State.isItemDeactivatedAfterEdit)
                    CommandManager::AddCommand(CreateScope<ComponentPropertyCommand<Sprite2DComponent>>(m_Scene,
                        selectedEntity.GetUUID(), s_Sprite2DBefore, c));

                UI::State flipXState = UI::DrawSwitch("Flip X", &c.flipX);
                if (flipXState.isItemActivated)            s_Sprite2DBefore = c;
                if (flipXState.isItemDeactivatedAfterEdit)
                    CommandManager::AddCommand(CreateScope<ComponentPropertyCommand<Sprite2DComponent>>(m_Scene,
                        selectedEntity.GetUUID(), s_Sprite2DBefore, c));

                UI::State flipYState = UI::DrawSwitch("Flip Y", &c.flipY);
                if (flipYState.isItemActivated)            s_Sprite2DBefore = c;
                if (flipYState.isItemDeactivatedAfterEdit)
                    CommandManager::AddCommand(CreateScope<ComponentPropertyCommand<Sprite2DComponent>>(m_Scene,
                        selectedEntity.GetUUID(), s_Sprite2DBefore, c));
            });
        });

        registry.Register(CompType_Animator2D, "Animator2D", 130, [](InspectorContext &ctx)
        {
            Scene *m_Scene = ctx.scene;
            EditorLayer *m_EditorLayer = ctx.editorLayer;
            Entity selectedEntity = ctx.entity;
            AssetManager *assetManager = ctx.assetManager;
            Project *project = m_EditorLayer ? m_EditorLayer->GetActiveProject().get() : nullptr;
            (void)m_Scene; (void)m_EditorLayer; (void)selectedEntity; (void)assetManager; (void)project;

            ctx.RenderComponent<Animator2DComponent>("Animator 2D", [ & ]()
            {
                auto &c = selectedEntity.GetComponent<Animator2DComponent>();

                bool isAnimatorLoaded = c.controllerHandle != AssetHandle(0);
                std::string animDropLabel = isAnimatorLoaded ? assetManager->GetAssetDisplayName(c.controllerHandle) : "Drop Here";
                UI::DrawButtonWithColumn("Controller", animDropLabel.c_str(), nullptr, [ &c ]()
                {
                    if (ImGui::BeginDragDropTarget())
                    {
                        if (const ImGuiPayload *payload = ImGui::AcceptDragDropPayload(DND_PAYLOAD_CONTENT_BROWSER_ITEM))
                        {
                            if (payload->Data && payload->DataSize == sizeof(AssetHandle))
                            {
                                AssetHandle handle = *static_cast<AssetHandle *>(payload->Data);
                                if (handle != AssetHandle(0))
                                {
                                    c.controllerHandle = handle;
                                }
                            }
                        }
                        ImGui::EndDragDropTarget();
                    }
                });

                if (isAnimatorLoaded)
                {
                    Ref<AnimatorController2D> animCtrl = assetManager->GetAsset<AnimatorController2D>(c.controllerHandle);
                    if (animCtrl && !animCtrl->states.empty())
                    {
                        std::vector<const char *> stateLabels;
                        stateLabels.reserve(animCtrl->states.size());

                        int currentStateIndex = 0;
                        for (size_t i = 0; i < animCtrl->states.size(); ++i)
                        {
                            stateLabels.push_back(animCtrl->states[i].name.c_str());
                            if (animCtrl->states[i].name == c.currentStateName)
                            {
                                currentStateIndex = static_cast<int>(i);
                            }
                        }

                        if (UI::DrawComboBox("Current State", stateLabels.data(), static_cast<int>(stateLabels.size()), &currentStateIndex))
                        {
                            c.currentStateName = animCtrl->states[static_cast<size_t>(currentStateIndex)].name;
                        }
                    }

                }
            });
        });

        registry.Register(CompType_PointLight2D, "PointLight2D", 140, [](InspectorContext &ctx)
        {
            Scene *m_Scene = ctx.scene;
            EditorLayer *m_EditorLayer = ctx.editorLayer;
            Entity selectedEntity = ctx.entity;
            AssetManager *assetManager = ctx.assetManager;
            Project *project = m_EditorLayer ? m_EditorLayer->GetActiveProject().get() : nullptr;
            (void)m_Scene; (void)m_EditorLayer; (void)selectedEntity; (void)assetManager; (void)project;

            ctx.RenderComponent<PointLight2DComponent>("Point Light 2D", [ & ]()
            {
                auto &c = selectedEntity.GetComponent<PointLight2DComponent>();
                UI::DrawSwitch("Enabled", &c.enabled);
                UI::DrawColorVec4("Color", c.color);
                UI::DrawFloatControl("Radius", &c.radius, 0.025f, 0.0f, 10000.0f);
                UI::DrawFloatControl("Intensity", &c.intensity, 0.025f, 0.0f, 10000.0f);
            });
        });

        registry.Register(CompType_Circle2D, "Circle2D", 150, [](InspectorContext &ctx)
        {
            Scene *m_Scene = ctx.scene;
            EditorLayer *m_EditorLayer = ctx.editorLayer;
            Entity selectedEntity = ctx.entity;
            AssetManager *assetManager = ctx.assetManager;
            Project *project = m_EditorLayer ? m_EditorLayer->GetActiveProject().get() : nullptr;
            (void)m_Scene; (void)m_EditorLayer; (void)selectedEntity; (void)assetManager; (void)project;

            ctx.RenderComponent<Circle2DComponent>("Circle 2D", [ & ]()
            {
                auto &c = selectedEntity.GetComponent<Circle2DComponent>();

                auto &compBefore = ctx.scratch->circle2DBefore;

                UI::State colorState = UI::DrawColorVec4("Color", c.color);
                if (colorState.isItemActivated)
                    compBefore = c;

                if (colorState.isItemDeactivatedAfterEdit)
                    CommandManager::AddCommand(CreateScope<ComponentPropertyCommand<Circle2DComponent>>(m_Scene, selectedEntity.GetUUID(), compBefore, c));
            });
        });

        registry.Register(CompType_Text, "Text", 310, [](InspectorContext &ctx)
        {
            Scene *m_Scene = ctx.scene;
            EditorLayer *m_EditorLayer = ctx.editorLayer;
            Entity selectedEntity = ctx.entity;
            AssetManager *assetManager = ctx.assetManager;
            Project *project = m_EditorLayer ? m_EditorLayer->GetActiveProject().get() : nullptr;
            (void)m_Scene; (void)m_EditorLayer; (void)selectedEntity; (void)assetManager; (void)project;

            ctx.RenderComponent<TextComponent>("Text", [ & ]()
            {
                auto &c = selectedEntity.GetComponent<TextComponent>();

                const bool isFontLoaded = c.fontHandle != AssetHandle(0);
                std::string fontLabel = isFontLoaded ? "Font Loaded" : "Drag Here";
                UI::DrawButtonWithColumn("Font", fontLabel.c_str(), nullptr, [ & ]()
                {
                    if (ImGui::BeginDragDropTarget())
                    {
                        if (const ImGuiPayload *payload = ImGui::AcceptDragDropPayload(DND_PAYLOAD_CONTENT_BROWSER_ITEM))
                        {
                            LOG_ASSERT(payload->DataSize == sizeof(AssetHandle), "WRONG ITEM, that should be an asset handle");
                            AssetHandle handle = *static_cast<AssetHandle *>(payload->Data);
                            if (assetManager->GetAssetType(handle) == AssetType::Font)
                            {
                                c.fontHandle = handle;
                            }
                        }
                        ImGui::EndDragDropTarget();
                    }

                    if (isFontLoaded)
                    {
                        ctx.DrawRevealAssetButton(c.fontHandle, "##RevealTextFont");
                        ImGui::SameLine(0.0f, 4.0f);
                        if (UI::IconButton("##ClearTextFont", ICON_LC_X, UI::ButtonVariant::Outline, UI::ButtonSize::IconSm, "Clear Font"))
                        {
                            c.fontHandle = AssetHandle(0);
                        }
                    }
                });

                const bool isMaterialLoaded = c.material2dHandle != AssetHandle(0);
                std::string materialLabel = isMaterialLoaded ? "Material Loaded" : "Drag Here";
                UI::DrawButtonWithColumn("Material", materialLabel.c_str(), nullptr, [ & ]()
                {
                    if (ImGui::BeginDragDropTarget())
                    {
                        if (const ImGuiPayload *payload = ImGui::AcceptDragDropPayload(DND_PAYLOAD_CONTENT_BROWSER_ITEM))
                        {
                            LOG_ASSERT(payload->DataSize == sizeof(AssetHandle), "WRONG ITEM, that should be an asset handle");
                            AssetHandle handle = *static_cast<AssetHandle *>(payload->Data);
                            if (assetManager->GetAssetType(handle) == AssetType::Material2D)
                            {
                                c.material2dHandle = handle;
                            }
                        }
                        ImGui::EndDragDropTarget();
                    }

                    if (isMaterialLoaded)
                    {
                        ctx.DrawRevealAssetButton(c.material2dHandle, "##RevealTextMaterial");
                        ImGui::SameLine(0.0f, 4.0f);
                        if (UI::IconButton("##ClearTextMaterial", ICON_LC_X, UI::ButtonVariant::Outline, UI::ButtonSize::IconSm, "Clear Material"))
                        {
                            c.material2dHandle = AssetHandle(0);
                        }
                    }
                });

                UI::TextArea("##text_component_area", c.text, "Text content...", ImVec2(-1.0f, 68.0f));

                UI::DrawColorVec4("Color", c.color);
                UI::DrawFloatControl("Font Size", &c.fontSize, 0.25f, 4.0f, 256.0f);
                UI::DrawFloatControl("Kerning", &c.kerning, 0.001f, -10.0f, 10.0f);
                UI::DrawFloatControl("Line Spacing", &c.lineSpacing, 0.001f, -10.0f, 10.0f);
                UI::DrawSwitch("Screen Space", &c.screenSpace);
                UI::DrawSwitch("Billboard", &c.billboard);
                UI::DrawSwitch("Center Align", &c.centerAlign);
            });
        });

    }
}
