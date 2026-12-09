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
    void RegisterScriptingComponentDrawers(InspectorComponentRegistry &registry)
    {
        registry.Register(CompType_Script, "Script", 340, [](InspectorContext &ctx)
        {
            Scene *m_Scene = ctx.scene;
            EditorLayer *m_EditorLayer = ctx.editorLayer;
            Entity selectedEntity = ctx.entity;
            AssetManager *assetManager = ctx.assetManager;
            Project *project = m_EditorLayer ? m_EditorLayer->GetActiveProject().get() : nullptr;
            (void)m_Scene; (void)m_EditorLayer; (void)selectedEntity; (void)assetManager; (void)project;

            ctx.RenderComponent<ScriptComponent>("C# Script", [ & ]()
            {
                auto &c = selectedEntity.GetComponent<ScriptComponent>();
                ScriptEngine *scriptEngine = ScriptEngine::GetInstance();

                bool scriptClassExist = scriptEngine->IsEntityClassExists(c.className);
                if (!scriptClassExist)
                {
                    ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.9f, 0.2f, 0.2f, 1.0f));
                }

                const bool isRunning = m_Scene && m_Scene->IsRunning();
                const auto &scriptStorage = scriptEngine->GetEntityScriptClassStorage();
                std::string currentScriptClasses = c.className;

                if (!scriptStorage.empty())
                {
                    std::vector<const char *> scriptClassLabels;
                    scriptClassLabels.reserve(scriptStorage.size());

                    int scriptClassIndex = 0;
                    for (size_t i = 0; i < scriptStorage.size(); ++i)
                    {
                        scriptClassLabels.push_back(scriptStorage[i].c_str());
                        if (scriptStorage[i] == currentScriptClasses)
                        {
                            scriptClassIndex = static_cast<int>(i);
                        }
                    }

                    ImGui::BeginDisabled(isRunning);
                    if (UI::DrawComboBox("Script Class", scriptClassLabels.data(), static_cast<int>(scriptClassLabels.size()), &scriptClassIndex))
                    {
                        currentScriptClasses = scriptStorage[static_cast<size_t>(scriptClassIndex)];
                        c.className = currentScriptClasses;
                    }
                    if (UI::Button("Detach Script", UI::ButtonVariant::Outline, UI::ButtonSize::Small, ImVec2(-1.0f, 22.0f), ICON_LC_UNLINK))
                        c.className = "Detached";
                    ImGui::EndDisabled();
                }

                const bool detached = c.className == "Detached";
                if (scriptClassExist && !detached)
                {
                    Ref<ScriptClass> scriptClass = scriptEngine->GetEntityClassByName(c.className);
                    if (scriptClass)
                    {
                        const uint64_t instanceId = selectedEntity.GetUUID();
                        auto classRegisteredInstanceField = scriptClass->GetInstanceFieldsById(instanceId);

                        if (!classRegisteredInstanceField)
                        {
                            std::unordered_map<std::string, ScriptInstanceField> emptyInstanceFields;
                            scriptClass->InsertInstanceFields(instanceId, emptyInstanceFields);
                            classRegisteredInstanceField = scriptClass->GetInstanceFieldsById(instanceId);
                        }

                        if (classRegisteredInstanceField)
                        {
                            for (const auto &name : scriptClass->GetOrderedFieldNames())
                            {
                                const auto &field = scriptClass->GetFields().at(name);
                                ImGui::PushID(name.c_str());

                                ScriptInstanceField dummy;
                                dummy.field = field;
                                auto it = classRegisteredInstanceField->find(name);
                                if (it != classRegisteredInstanceField->end())
                                {
                                    dummy = it->second;
                                }
                                else if (scriptClass->GetDefaultFields().contains(name))
                                {
                                    dummy = scriptClass->GetDefaultFields().at(name);
                                }
                                else if (scriptEngine->GetScriptHost())
                                {
                                    char buffer[64] = { 0 };
                                    if (scriptEngine->GetScriptHost()->GetInstanceFieldValue(instanceId, name, buffer, sizeof(buffer)))
                                    {
                                        dummy.SetValueRaw(buffer, sizeof(buffer));
                                    }
                                }

                                switch (field.Type)
                                {
                                case ScriptFieldType::Bool:
                                {
                                    auto data = dummy.GetValue<bool>();
                                    if (UI::DrawSwitch(name.c_str(), &data))
                                    {
                                        dummy.SetValue<bool>(data);
                                        (*classRegisteredInstanceField)[name] = dummy;
                                        if (c.runtimeScriptInstance)
                                            c.runtimeScriptInstance->SetFieldValue<bool>(name, data);
                                    }
                                    break;
                                }
                                case ScriptFieldType::String:
                                {
                                    auto data = dummy.GetValue<std::string>();
                                    char buffer[256];
                                    memset(buffer, 0, sizeof(buffer));
                                    strncpy(buffer, data.c_str(), sizeof(buffer) - 1);

                                    ImGui::BeginColumns(name.c_str(), 2);
                                    ImGui::SetColumnWidth(0, 100.0f);
                                    ImGui::Text("%s", name.c_str());
                                    ImGui::NextColumn();

                                    ImGui::PushItemWidth(ImGui::GetContentRegionAvail().x);
                                    if (ImGui::InputText("##StringControl", buffer, sizeof(buffer)))
                                    {
                                        std::string newData(buffer);
                                        dummy.SetValue<std::string>(newData);
                                        (*classRegisteredInstanceField)[name] = dummy;
                                        if (c.runtimeScriptInstance)
                                            c.runtimeScriptInstance->SetFieldValue<std::string>(name, newData);
                                    }
                                    ImGui::PopItemWidth();
                                    ImGui::EndColumns();
                                    break;
                                }
                                case ScriptFieldType::Float:
                                {
                                    auto data = dummy.GetValue<float>();
                                    bool changed = (field.uiType == FieldUIType::Slider)
                                        ? UI::DrawSliderFloat(name.c_str(), &data, field.minValue, field.maxValue)
                                        : UI::DrawFloatControl(name.c_str(), &data, field.speed, -FLT_MAX, FLT_MAX);
                                    if (changed)
                                    {
                                        dummy.SetValue<float>(data);
                                        (*classRegisteredInstanceField)[name] = dummy;
                                        if (c.runtimeScriptInstance)
                                            c.runtimeScriptInstance->SetFieldValue<float>(name, data);
                                    }
                                    break;
                                }
                                case ScriptFieldType::Int:
                                {
                                    auto data = dummy.GetValue<int>();
                                    bool changed = (field.uiType == FieldUIType::Slider)
                                        ? UI::DrawSliderInt(name.c_str(), &data, static_cast<int>(field.minValue), static_cast<int>(field.maxValue))
                                        : UI::DrawIntControl(name.c_str(), &data, 1.0f, INT_MIN, INT_MAX);
                                    if (changed)
                                    {
                                        dummy.SetValue<int>(data);
                                        (*classRegisteredInstanceField)[name] = dummy;
                                        if (c.runtimeScriptInstance)
                                            c.runtimeScriptInstance->SetFieldValue<int>(name, data);
                                    }
                                    break;
                                }
                                case ScriptFieldType::UInt:
                                {
                                    auto val = dummy.GetValue<uint32_t>();
                                    int data = static_cast<int>(val);
                                    bool changed = (field.uiType == FieldUIType::Slider)
                                        ? UI::DrawSliderInt(name.c_str(), &data, static_cast<int>(field.minValue), static_cast<int>(field.maxValue))
                                        : UI::DrawIntControl(name.c_str(), &data, 1.0f, 0, INT_MAX);
                                    if (changed)
                                    {
                                        val = static_cast<uint32_t>(data);
                                        dummy.SetValue<uint32_t>(val);
                                        (*classRegisteredInstanceField)[name] = dummy;
                                        if (c.runtimeScriptInstance)
                                            c.runtimeScriptInstance->SetFieldValue<uint32_t>(name, val);
                                    }
                                    break;
                                }
                                case ScriptFieldType::Byte:
                                {
                                    auto val = dummy.GetValue<uint8_t>();
                                    int data = static_cast<int>(val);
                                    bool changed = (field.uiType == FieldUIType::Slider)
                                        ? UI::DrawSliderInt(name.c_str(), &data, static_cast<int>(field.minValue), static_cast<int>(field.maxValue))
                                        : UI::DrawIntControl(name.c_str(), &data, 1.0f, 0, 255);
                                    if (changed)
                                    {
                                        val = static_cast<uint8_t>(data);
                                        dummy.SetValue<uint8_t>(val);
                                        (*classRegisteredInstanceField)[name] = dummy;
                                        if (c.runtimeScriptInstance)
                                            c.runtimeScriptInstance->SetFieldValue<uint8_t>(name, val);
                                    }
                                    break;
                                }
                                case ScriptFieldType::SByte:
                                {
                                    auto val = dummy.GetValue<int8_t>();
                                    int data = static_cast<int>(val);
                                    bool changed = (field.uiType == FieldUIType::Slider)
                                        ? UI::DrawSliderInt(name.c_str(), &data, static_cast<int>(field.minValue), static_cast<int>(field.maxValue))
                                        : UI::DrawIntControl(name.c_str(), &data, 1.0f, -128, 127);
                                    if (changed)
                                    {
                                        val = static_cast<int8_t>(data);
                                        dummy.SetValue<int8_t>(val);
                                        (*classRegisteredInstanceField)[name] = dummy;
                                        if (c.runtimeScriptInstance)
                                            c.runtimeScriptInstance->SetFieldValue<int8_t>(name, val);
                                    }
                                    break;
                                }
                                case ScriptFieldType::Short:
                                {
                                    auto val = dummy.GetValue<int16_t>();
                                    int data = static_cast<int>(val);
                                    bool changed = (field.uiType == FieldUIType::Slider)
                                        ? UI::DrawSliderInt(name.c_str(), &data, static_cast<int>(field.minValue), static_cast<int>(field.maxValue))
                                        : UI::DrawIntControl(name.c_str(), &data, 1.0f, SHRT_MIN, SHRT_MAX);
                                    if (changed)
                                    {
                                        val = static_cast<int16_t>(data);
                                        dummy.SetValue<int16_t>(val);
                                        (*classRegisteredInstanceField)[name] = dummy;
                                        if (c.runtimeScriptInstance)
                                            c.runtimeScriptInstance->SetFieldValue<int16_t>(name, val);
                                    }
                                    break;
                                }
                                case ScriptFieldType::UShort:
                                {
                                    auto val = dummy.GetValue<uint16_t>();
                                    int data = static_cast<int>(val);
                                    bool changed = (field.uiType == FieldUIType::Slider)
                                        ? UI::DrawSliderInt(name.c_str(), &data, static_cast<int>(field.minValue), static_cast<int>(field.maxValue))
                                        : UI::DrawIntControl(name.c_str(), &data, 1.0f, 0, USHRT_MAX);
                                    if (changed)
                                    {
                                        val = static_cast<uint16_t>(data);
                                        dummy.SetValue<uint16_t>(val);
                                        (*classRegisteredInstanceField)[name] = dummy;
                                        if (c.runtimeScriptInstance)
                                            c.runtimeScriptInstance->SetFieldValue<uint16_t>(name, val);
                                    }
                                    break;
                                }
                                case ScriptFieldType::Long:
                                {
                                    auto val = dummy.GetValue<int64_t>();
                                    int data = static_cast<int>(val);
                                    bool changed = (field.uiType == FieldUIType::Slider)
                                        ? UI::DrawSliderInt(name.c_str(), &data, static_cast<int>(field.minValue), static_cast<int>(field.maxValue))
                                        : UI::DrawIntControl(name.c_str(), &data, 1.0f, INT_MIN, INT_MAX);
                                    if (changed)
                                    {
                                        val = static_cast<int64_t>(data);
                                        dummy.SetValue<int64_t>(val);
                                        (*classRegisteredInstanceField)[name] = dummy;
                                        if (c.runtimeScriptInstance)
                                            c.runtimeScriptInstance->SetFieldValue<int64_t>(name, val);
                                    }
                                    break;
                                }
                                case ScriptFieldType::ULong:
                                {
                                    auto val = dummy.GetValue<uint64_t>();
                                    int data = static_cast<int>(val);
                                    bool changed = (field.uiType == FieldUIType::Slider)
                                        ? UI::DrawSliderInt(name.c_str(), &data, static_cast<int>(field.minValue), static_cast<int>(field.maxValue))
                                        : UI::DrawIntControl(name.c_str(), &data, 1.0f, 0, INT_MAX);
                                    if (changed)
                                    {
                                        val = static_cast<uint64_t>(data);
                                        dummy.SetValue<uint64_t>(val);
                                        (*classRegisteredInstanceField)[name] = dummy;
                                        if (c.runtimeScriptInstance)
                                            c.runtimeScriptInstance->SetFieldValue<uint64_t>(name, val);
                                    }
                                    break;
                                }
                                case ScriptFieldType::Enum:
                                {
                                    auto data = dummy.GetValue<int>();
                                    const auto &enumNames = field.EnumNames;
                                    const auto &enumValues = field.EnumValues;

                                    int selectedIndex = -1;
                                    for (int i = 0; i < (int)enumValues.size(); ++i)
                                    {
                                        if (enumValues[i] == data)
                                        {
                                            selectedIndex = i;
                                            break;
                                        }
                                    }

                                    std::vector<const char *> labels;
                                    for (const auto &n : enumNames)
                                        labels.push_back(n.c_str());

                                    if (UI::DrawComboBox(name.c_str(), labels.data(), (int)labels.size(), &selectedIndex))
                                    {
                                        data = enumValues[selectedIndex];
                                        dummy.SetValue<int>(data);
                                        (*classRegisteredInstanceField)[name] = dummy;
                                        if (c.runtimeScriptInstance)
                                            c.runtimeScriptInstance->SetFieldValue<int>(name, data);
                                    }
                                    break;
                                }
                                case ScriptFieldType::Double:
                                {
                                    auto dData = dummy.GetValue<double>();
                                    float data = static_cast<float>(dData);
                                    bool changed = (field.uiType == FieldUIType::Slider)
                                        ? UI::DrawSliderFloat(name.c_str(), &data, field.minValue, field.maxValue)
                                        : UI::DrawFloatControl(name.c_str(), &data, field.speed, -FLT_MAX, FLT_MAX);
                                    if (changed)
                                    {
                                        dData = static_cast<double>(data);
                                        dummy.SetValue<double>(dData);
                                        (*classRegisteredInstanceField)[name] = dummy;
                                        if (c.runtimeScriptInstance)
                                            c.runtimeScriptInstance->SetFieldValue<double>(name, dData);
                                    }
                                    break;
                                }
                                case ScriptFieldType::Vector2:
                                {
                                    auto data = dummy.GetValue<glm::vec2>();
                                    if (UI::DrawVec2Control(name.c_str(), data, field.speed))
                                    {
                                        dummy.SetValue<glm::vec2>(data);
                                        (*classRegisteredInstanceField)[name] = dummy;
                                        if (c.runtimeScriptInstance)
                                            c.runtimeScriptInstance->SetFieldValue<glm::vec2>(name, data);
                                    }
                                    break;
                                }
                                case ScriptFieldType::Vector3:
                                {
                                    auto data = dummy.GetValue<glm::vec3>();
                                    if (UI::DrawVec3Control(name.c_str(), data, field.speed))
                                    {
                                        dummy.SetValue<glm::vec3>(data);
                                        (*classRegisteredInstanceField)[name] = dummy;
                                        if (c.runtimeScriptInstance)
                                            c.runtimeScriptInstance->SetFieldValue<glm::vec3>(name, data);
                                    }
                                    break;
                                }
                                case ScriptFieldType::Vector4:
                                {
                                    auto data = dummy.GetValue<glm::vec4>();
                                    if (UI::DrawVec4Control(name.c_str(), data, field.speed))
                                    {
                                        dummy.SetValue<glm::vec4>(data);
                                        (*classRegisteredInstanceField)[name] = dummy;
                                        if (c.runtimeScriptInstance)
                                            c.runtimeScriptInstance->SetFieldValue<glm::vec4>(name, data);
                                    }
                                    break;
                                }
                                case ScriptFieldType::Quat:
                                {
                                    auto data = dummy.GetValue<glm::quat>();
                                    glm::vec4 vec = { data.x, data.y, data.z, data.w };
                                    if (UI::DrawVec4Control(name.c_str(), vec, field.speed))
                                    {
                                        data = { vec.w, vec.x, vec.y, vec.z };
                                        dummy.SetValue<glm::quat>(data);
                                        (*classRegisteredInstanceField)[name] = dummy;
                                        if (c.runtimeScriptInstance)
                                            c.runtimeScriptInstance->SetFieldValue<glm::quat>(name, data);
                                    }
                                    break;
                                }
                                case ScriptFieldType::Color:
                                {
                                    auto data = dummy.GetValue<glm::vec4>();
                                    if (UI::DrawColorVec4(name.c_str(), data))
                                    {
                                        dummy.SetValue<glm::vec4>(data);
                                        (*classRegisteredInstanceField)[name] = dummy;
                                        if (c.runtimeScriptInstance)
                                            c.runtimeScriptInstance->SetFieldValue<glm::vec4>(name, data);
                                    }
                                    break;
                                }
                                case ScriptFieldType::Entity:
                                case ScriptFieldType::Asset:
                                {
                                    auto handle = dummy.GetValue<uint64_t>();
                                    std::string label = "Drag Here";

                                    if (field.Type == ScriptFieldType::Entity)
                                    {
                                        if (handle)
                                        {
                                            Entity e = SceneManager::GetEntity(m_Scene, UUID(handle));
                                            if (e)
                                                label = e.GetName();
                                        }
                                    }
                                    else if (field.Type == ScriptFieldType::Asset)
                                    {
                                        if (handle)
                                        {
                                            label = assetManager->GetAssetDisplayName(AssetHandle(handle));
                                        }
                                    }

                                    ImGui::BeginDisabled(isRunning);
                                    UI::DrawButtonWithColumn(name.c_str(), label.c_str(), nullptr, [ & ]()
                                    {
                                        if (ImGui::BeginDragDropTarget())
                                        {
                                            if (field.Type == ScriptFieldType::Entity)
                                            {
                                                if (const ImGuiPayload *payload = ImGui::AcceptDragDropPayload(DND_PAYLOAD_ENTITY_SOURCE_ITEM))
                                                {
                                                    const size_t count = payload->DataSize / sizeof(UUID);
                                                    auto UUIDs = static_cast<UUID *>(payload->Data);

                                                    // TODO: Support multiple entities drag and drop

                                                    // Get first entity from the payload
                                                    if (count > 0)
                                                    {
                                                        UUID entityUUID = UUIDs[0];
                                                        Entity src { SceneManager::GetEntity(m_Scene, entityUUID) };
                                                        if (src)
                                                        {
                                                            uint64_t id = (uint64_t)src.GetUUID();
                                                            dummy.SetValue<uint64_t>(id);
                                                            (*classRegisteredInstanceField)[name] = dummy;
                                                            if (c.runtimeScriptInstance)
                                                                c.runtimeScriptInstance->SetFieldValue<uint64_t>(name, id);
                                                        }
                                                    }
                                                }
                                            }
                                            else if (field.Type == ScriptFieldType::Asset)
                                            {
                                                if (const ImGuiPayload *payload = ImGui::AcceptDragDropPayload(DND_PAYLOAD_CONTENT_BROWSER_ITEM))
                                                {
                                                    LOG_ASSERT(payload->DataSize == sizeof(AssetHandle), "WRONG ASSET ITEM");
                                                    if (payload->DataSize == sizeof(AssetHandle))
                                                    {
                                                        AssetHandle h = *static_cast<AssetHandle *>(payload->Data);
                                                        uint64_t id = (uint64_t)h;
                                                        dummy.SetValue<uint64_t>(id);
                                                        (*classRegisteredInstanceField)[name] = dummy;
                                                        if (c.runtimeScriptInstance)
                                                            c.runtimeScriptInstance->SetFieldValue<uint64_t>(name, id);
                                                    }
                                                }
                                            }
                                            ImGui::EndDragDropTarget();
                                        }

                                        if (ImGui::IsItemHovered())
                                        {
                                            if (ImGui::IsMouseClicked(ImGuiMouseButton_Right))
                                            {
                                                uint64_t id = 0;
                                                dummy.SetValue<uint64_t>(id);
                                                (*classRegisteredInstanceField)[name] = dummy;
                                                if (c.runtimeScriptInstance)
                                                    c.runtimeScriptInstance->SetFieldValue<uint64_t>(name, id);
                                            }

                                            ImGui::BeginTooltip();
                                            if (handle)
                                            {
                                                if (field.Type == ScriptFieldType::Entity)
                                                {
                                                    Entity e = SceneManager::GetEntity(m_Scene, UUID(handle));
                                                    if (e) ImGui::Text("Entity Name : %s\nEntity ID : %llu", e.GetName().c_str(), handle);
                                                    else ImGui::Text("Invalid Entity");
                                                }
                                                else
                                                {
                                                    AssetMetaData metadata = assetManager->GetMetaData(AssetHandle(handle));
                                                    ImGui::Text("Asset Name : %s\nAsset ID : %llu\nType : %s", assetManager->GetAssetDisplayName(AssetHandle(handle)).c_str(), handle, AssetTypeToString(metadata.type).c_str());
                                                }
                                            }
                                            else
                                            {
                                                ImGui::Text(field.Type == ScriptFieldType::Entity ? "Empty Entity" : "Empty Asset");
                                            }
                                            ImGui::EndTooltip();
                                        }
                                    });
                                    if (handle)
                                    {
                                        ImGui::SameLine(0.0f, 4.0f);
                                        if (UI::IconButton("##ClearCSScriptField", ICON_LC_X, UI::ButtonVariant::Outline, UI::ButtonSize::IconSm, "Clear"))
                                        {
                                            dummy.SetValue<uint64_t>(0);
                                            (*classRegisteredInstanceField)[name] = dummy;
                                            if (c.runtimeScriptInstance)
                                            {
                                                c.runtimeScriptInstance->SetFieldValue<uint64_t>(name, 0);
                                            }
                                        }
                                    }
                                    ImGui::EndDisabled();

                                    break;
                                }
                                }
                                ImGui::PopID();
                            }
                        }

                    }
                }

                if (!scriptClassExist)
                {
                    ImGui::PopStyleColor();
                }
            });
        });

        registry.Register(CompType_LuaScript, "LuaScript", 350, [](InspectorContext &ctx)
        {
            Scene *m_Scene = ctx.scene;
            EditorLayer *m_EditorLayer = ctx.editorLayer;
            Entity selectedEntity = ctx.entity;
            AssetManager *assetManager = ctx.assetManager;
            Project *project = m_EditorLayer ? m_EditorLayer->GetActiveProject().get() : nullptr;
            (void)m_Scene; (void)m_EditorLayer; (void)selectedEntity; (void)assetManager; (void)project;

            ctx.RenderComponent<LuaScriptComponent>("Lua Script", [ & ]()
            {
                auto &component = selectedEntity.GetComponent<LuaScriptComponent>();
                const bool isRunning = m_Scene && m_Scene->IsRunning();

                std::string label = "Drag Lua Script Here";
                const bool isLoaded = component.scriptHandle != AssetHandle(0);
                if (isLoaded)
                {
                    std::string assetName = assetManager->GetAssetDisplayName(component.scriptHandle);
                    if (!assetName.empty())
                        label = assetName;
                    else if (!component.scriptPath.empty())
                        label = component.scriptPath.filename().generic_string();
                }
                else if (!component.scriptPath.empty())
                {
                    label = component.scriptPath.filename().generic_string();
                }

                UI::DrawButtonWithColumn("Script Asset", label.c_str(), nullptr, [ & ]()
                {
                    if (ImGui::BeginDragDropTarget())
                    {
                        if (const ImGuiPayload *payload = ImGui::AcceptDragDropPayload(DND_PAYLOAD_CONTENT_BROWSER_ITEM))
                        {
                            if (payload->DataSize == sizeof(AssetHandle))
                            {
                                AssetHandle handle = *static_cast<const AssetHandle *>(payload->Data);
                                AssetMetaData metadata = assetManager->GetMetaData(handle);
                                if (metadata.type == AssetType::LuaScript || metadata.filepath.extension() == ".lua")
                                {
                                    component.scriptHandle = handle;
                                    component.scriptPath = metadata.filepath;
                                    component.fields.clear();
                                    m_Scene->SetDirtyFlag(true);

                                    if (isRunning && m_Scene->GetLuaScriptRuntime())
                                    {
                                        m_Scene->GetLuaScriptRuntime()->CreateInstance(selectedEntity.GetUUID(), component.scriptPath, component.scriptHandle);
                                    }
                                }
                            }
                        }
                        ImGui::EndDragDropTarget();
                    }

                    if (isLoaded)
                    {
                        ctx.DrawRevealAssetButton(component.scriptHandle, "##RevealLuaScript");
                        ImGui::SameLine(0.0f, 4.0f);
                        if (UI::IconButton("##ClearLuaScript", ICON_LC_X, UI::ButtonVariant::Outline, UI::ButtonSize::IconSm, "Clear Script"))
                        {
                            component.scriptHandle = AssetHandle(0);
                            component.scriptPath.clear();
                            component.fields.clear();
                            m_Scene->SetDirtyFlag(true);

                            if (isRunning && m_Scene->GetLuaScriptRuntime())
                            {
                                m_Scene->GetLuaScriptRuntime()->DestroyInstance(selectedEntity.GetUUID());
                            }
                        }
                    }
                });

                if (component.scriptHandle != AssetHandle(0))
                {
                    ImGui::TextDisabled("Handle: %llu", static_cast<unsigned long long>(static_cast<uint64_t>(component.scriptHandle)));
                }
                if (!component.scriptPath.empty())
                {
                    ImGui::TextDisabled("Path: %s", component.scriptPath.generic_string().c_str());
                }

                // Resolve script filepath for metadata inspection
                std::filesystem::path resolvedScriptPath = component.scriptPath;
                if (component.scriptHandle != AssetHandle(0) && assetManager)
                {
                    const auto &meta = assetManager->GetMetaData(component.scriptHandle);
                    if (!meta.filepath.empty())
                        resolvedScriptPath = meta.filepath;
                }
                if (!resolvedScriptPath.empty() && !resolvedScriptPath.is_absolute() && m_Scene && m_Scene->GetProject())
                {
                    Project *proj = m_Scene->GetProject();
                    const std::filesystem::path dirCandidate = (proj->GetDirectory() / resolvedScriptPath).lexically_normal();
                    resolvedScriptPath = std::filesystem::exists(dirCandidate)
                        ? dirCandidate
                        : proj->GetProjectFilepath(resolvedScriptPath);
                }

                // Render exposed Lua fields (from runtime instance if playing, else cached Edit-mode inspection)
                std::vector<LuaFieldDesc> inspectedFields;
                const std::vector<LuaFieldDesc> *luaFieldsPtr = nullptr;
                if (isRunning && m_Scene->GetLuaScriptRuntime())
                {
                    luaFieldsPtr = m_Scene->GetLuaScriptRuntime()->GetInstanceFields(selectedEntity.GetUUID());
                }
                if (!luaFieldsPtr && !resolvedScriptPath.empty())
                {
                    inspectedFields = lua::Script::GetOrInspectFields(resolvedScriptPath);
                    luaFieldsPtr = &inspectedFields;
                }

                if (luaFieldsPtr && !luaFieldsPtr->empty())
                {
                    ImGui::SeparatorText("Fields");
                    for (const LuaFieldDesc &desc : *luaFieldsPtr)
                    {
                        ImGui::PushID(desc.name.c_str());

                        LuaFieldValue curValue = desc.defaultValue;
                        if (auto it = component.fields.find(desc.name); it != component.fields.end())
                        {
                            if (IsLuaFieldValueCompatible(desc.type, it->second.value))
                                curValue = it->second.value;
                            else if (desc.type == ScriptFieldType::Float && std::holds_alternative<int32_t>(it->second.value))
                                curValue = static_cast<float>(std::get<int32_t>(it->second.value));
                            else if (desc.type == ScriptFieldType::Int && std::holds_alternative<float>(it->second.value))
                                curValue = static_cast<int32_t>(std::get<float>(it->second.value));
                        }
                        if (isRunning && m_Scene->GetLuaScriptRuntime())
                        {
                            LuaFieldValue liveValue;
                            if (m_Scene->GetLuaScriptRuntime()->GetFieldValue(selectedEntity.GetUUID(), desc.name, liveValue))
                                curValue = liveValue;
                        }
                        curValue = ClampLuaFieldValue(desc, curValue);

                        auto commitValue = [ & ](const LuaFieldValue &newValue)
                        {
                            const LuaFieldValue clamped = ClampLuaFieldValue(desc, newValue);
                            component.fields[desc.name] = LuaSerializedField { desc.type, clamped };
                            m_Scene->SetDirtyFlag(true);
                            if (isRunning && m_Scene->GetLuaScriptRuntime())
                            {
                                m_Scene->GetLuaScriptRuntime()->SetFieldValue(selectedEntity.GetUUID(), desc.name, clamped);
                            }
                        };

                        switch (desc.type)
                        {
                        case ScriptFieldType::Bool:
                        {
                            bool data = std::holds_alternative<bool>(curValue) ? std::get<bool>(curValue) : false;
                            if (UI::DrawSwitch(desc.name.c_str(), &data))
                                commitValue(data);
                            break;
                        }
                        case ScriptFieldType::Int:
                        {
                            int data = std::holds_alternative<int32_t>(curValue) ? std::get<int32_t>(curValue) : 0;
                            const int minV = desc.hasMin ? static_cast<int>(desc.minValue) : INT_MIN;
                            const int maxV = desc.hasMax ? static_cast<int>(desc.maxValue) : INT_MAX;
                            const int defV = std::holds_alternative<int32_t>(desc.defaultValue) ? std::get<int32_t>(desc.defaultValue) : 0;
                            bool changed = (desc.uiType == FieldUIType::Slider)
                                ? UI::DrawSliderInt(desc.name.c_str(), &data, desc.hasMin ? minV : 0, desc.hasMax ? maxV : 100)
                                : UI::DrawIntControl(desc.name.c_str(), &data, std::max(1.0f, desc.speed), minV, maxV, defV);
                            if (changed)
                                commitValue(static_cast<int32_t>(data));
                            break;
                        }
                        case ScriptFieldType::Float:
                        {
                            float data = std::holds_alternative<float>(curValue) ? std::get<float>(curValue) : 0.0f;
                            const float minV = desc.hasMin ? desc.minValue : -FLT_MAX;
                            const float maxV = desc.hasMax ? desc.maxValue : FLT_MAX;
                            const float defV = std::holds_alternative<float>(desc.defaultValue) ? std::get<float>(desc.defaultValue) : 0.0f;
                            bool changed = (desc.uiType == FieldUIType::Slider)
                                ? UI::DrawSliderFloat(desc.name.c_str(), &data, desc.hasMin ? minV : 0.0f, desc.hasMax ? maxV : 1.0f)
                                : UI::DrawFloatControl(desc.name.c_str(), &data, desc.speed, minV, maxV, defV);
                            if (changed)
                                commitValue(data);
                            break;
                        }
                        case ScriptFieldType::String:
                        {
                            std::string data = std::holds_alternative<std::string>(curValue) ? std::get<std::string>(curValue) : std::string();
                            if (UI::DrawTextControl(desc.name.c_str(), data))
                            {
                                commitValue(data);
                            }
                            break;
                        }
                        case ScriptFieldType::Vector2:
                        {
                            glm::vec2 data = std::holds_alternative<glm::vec2>(curValue) ? std::get<glm::vec2>(curValue) : glm::vec2(0.0f);
                            if (UI::DrawVec2Control(desc.name.c_str(), data, desc.speed))
                                commitValue(data);
                            break;
                        }
                        case ScriptFieldType::Vector3:
                        {
                            glm::vec3 data = std::holds_alternative<glm::vec3>(curValue) ? std::get<glm::vec3>(curValue) : glm::vec3(0.0f);
                            if (UI::DrawVec3Control(desc.name.c_str(), data, desc.speed))
                                commitValue(data);
                            break;
                        }
                        case ScriptFieldType::Vector4:
                        {
                            glm::vec4 data = std::holds_alternative<glm::vec4>(curValue) ? std::get<glm::vec4>(curValue) : glm::vec4(0.0f);
                            if (UI::DrawVec4Control(desc.name.c_str(), data, desc.speed))
                                commitValue(data);
                            break;
                        }
                        case ScriptFieldType::Color:
                        {
                            glm::vec4 data = std::holds_alternative<glm::vec4>(curValue) ? std::get<glm::vec4>(curValue) : glm::vec4(1.0f);
                            if (UI::DrawColorVec4(desc.name.c_str(), data))
                                commitValue(data);
                            break;
                        }
                        case ScriptFieldType::Enum:
                        {
                            if (!desc.enumNames.empty())
                            {
                                int selectedIndex = 0;
                                if (std::holds_alternative<std::string>(curValue))
                                {
                                    const std::string &curStr = std::get<std::string>(curValue);
                                    for (int i = 0; i < static_cast<int>(desc.enumNames.size()); ++i)
                                    {
                                        if (desc.enumNames[static_cast<size_t>(i)] == curStr)
                                        {
                                            selectedIndex = i;
                                            break;
                                        }
                                    }
                                }
                                else if (std::holds_alternative<int32_t>(curValue))
                                {
                                    const int idx = std::get<int32_t>(curValue) - 1;
                                    if (idx >= 0 && idx < static_cast<int>(desc.enumNames.size()))
                                        selectedIndex = idx;
                                }

                                std::vector<const char *> labels;
                                labels.reserve(desc.enumNames.size());
                                for (const auto &opt : desc.enumNames)
                                    labels.push_back(opt.c_str());

                                if (UI::DrawComboBox(desc.name.c_str(), labels.data(), static_cast<int>(labels.size()), &selectedIndex))
                                {
                                    if (std::holds_alternative<int32_t>(desc.defaultValue))
                                        commitValue(static_cast<int32_t>(selectedIndex + 1));
                                    else
                                        commitValue(desc.enumNames[static_cast<size_t>(selectedIndex)]);
                                }
                            }
                            break;
                        }
                        case ScriptFieldType::Entity:
                        case ScriptFieldType::Asset:
                        {
                            const uint64_t handle = std::holds_alternative<uint64_t>(curValue) ? std::get<uint64_t>(curValue) : 0ULL;
                            std::string refLabel = desc.type == ScriptFieldType::Entity ? "Drag Entity Here" : "Drag Asset Here";
                            if (handle != 0)
                            {
                                if (desc.type == ScriptFieldType::Entity)
                                {
                                    Entity refEntity = SceneManager::GetEntity(m_Scene, UUID(handle));
                                    refLabel = refEntity ? refEntity.GetName() : "Missing Entity";
                                }
                                else if (assetManager)
                                {
                                    refLabel = assetManager->GetAssetDisplayName(AssetHandle(handle));
                                }
                            }

                            UI::DrawButtonWithColumn(desc.name.c_str(), refLabel.c_str(), nullptr, [ & ]()
                            {
                                if (ImGui::BeginDragDropTarget())
                                {
                                    if (desc.type == ScriptFieldType::Entity)
                                    {
                                        if (const ImGuiPayload *payload = ImGui::AcceptDragDropPayload(DND_PAYLOAD_ENTITY_SOURCE_ITEM))
                                        {
                                            const size_t count = payload->DataSize / sizeof(UUID);
                                            auto *uuids = static_cast<const UUID *>(payload->Data);
                                            if (count > 0)
                                            {
                                                Entity src = SceneManager::GetEntity(m_Scene, uuids[0]);
                                                if (src)
                                                    commitValue(static_cast<uint64_t>(src.GetUUID()));
                                            }
                                        }
                                    }
                                    else if (assetManager)
                                    {
                                        if (const ImGuiPayload *payload = ImGui::AcceptDragDropPayload(DND_PAYLOAD_CONTENT_BROWSER_ITEM))
                                        {
                                            if (payload->DataSize == sizeof(AssetHandle))
                                            {
                                                const AssetHandle h = *static_cast<const AssetHandle *>(payload->Data);
                                                bool accept = true;
                                                if (!desc.assetTypeFilter.empty())
                                                {
                                                    const AssetMetaData meta = assetManager->GetMetaData(h);
                                                    const std::string actual = stringutils::ToLower(AssetTypeToString(meta.type));
                                                    const std::string expected = stringutils::ToLower(desc.assetTypeFilter);
                                                    accept = (actual == expected);
                                                }
                                                if (accept)
                                                    commitValue(static_cast<uint64_t>(h));
                                            }
                                        }
                                    }
                                    ImGui::EndDragDropTarget();
                                }

                                if (handle != 0)
                                {
                                    ImGui::SameLine(0.0f, 4.0f);
                                    if (UI::IconButton("##ClearLuaRef", ICON_LC_X, UI::ButtonVariant::Outline, UI::ButtonSize::IconSm, "Clear"))
                                        commitValue(uint64_t(0));
                                }
                            });
                            break;
                        }
                        default:
                            break;
                        }

                        if (!desc.tooltip.empty() && ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal))
                        {
                            ImGui::SetTooltip("%s", desc.tooltip.c_str());
                        }

                        if (UI::BeginContextMenu("##LuaFieldResetCtx"))
                        {
                            if (UI::ContextMenuItem("Reset to Default", nullptr, ICON_LC_ROTATE_CCW))
                            {
                                component.fields.erase(desc.name);
                                m_Scene->SetDirtyFlag(true);
                                if (isRunning && m_Scene->GetLuaScriptRuntime())
                                {
                                    m_Scene->GetLuaScriptRuntime()->SetFieldValue(selectedEntity.GetUUID(), desc.name, desc.defaultValue);
                                }
                            }
                            UI::EndContextMenu();
                        }

                        ImGui::PopID();
                    }
                }

                if (UI::Button("Reload Script", UI::ButtonVariant::Outline, UI::ButtonSize::Small, ImVec2(-1.0f, 22.0f), ICON_LC_REFRESH_CW))
                {
                    lua::Script::InvalidateFieldCache(resolvedScriptPath);
                    if (isRunning && m_Scene->GetLuaScriptRuntime())
                    {
                        m_Scene->GetLuaScriptRuntime()->ReloadInstance(selectedEntity.GetUUID());
                    }
                    else if (component.scriptHandle != AssetHandle(0) && assetManager)
                    {
                        auto script = assetManager->GetAsset<lua::Script>(component.scriptHandle);
                        if (script)
                            script->Reload();
                    }
                }
            });
        });

    }
}
