// Copyright (c) 2026 Evangelion Manuhutu | IGNITE STUDIO

#pragma once
#ifndef IGN_EDITOR_INSPECTOR_CONTEXT_HPP
#define IGN_EDITOR_INSPECTOR_CONTEXT_HPP

#include "ignite/asset/asset.hpp"
#include "ignite/core/uuid.hpp"
#include "ignite/core/command.hpp"
#include "ignite/scene/component.hpp"
#include "ignite/scene/component_property_command.hpp"
#include "ignite/scene/entity.hpp"
#include "ignite/scene/entity_command_manager.hpp"
#include "ignite/scene/icomponent.hpp"
#include "ignite/scene/scene.hpp"
#include "ignite/imgui/ui/ui.hpp"
#include "ignite/imgui/ui/icons_lucide.hpp"

#include <functional>
#include <string>
#include <string_view>

namespace ignite
{
    class EditorLayer;
    class ScenePanel;
    class AssetEditorPanel;
    class AssetManager;

    enum class InspectorTargetKind : uint8_t
    {
        None = 0,
        SceneEntity,
        AssetEditor
    };

    struct InspectorTarget
    {
        InspectorTargetKind kind = InspectorTargetKind::None;
        UUID entityUUID = UUID(0);
        AssetHandle assetHandle = AssetHandle(0);

        bool IsValid() const
        {
            if (kind == InspectorTargetKind::SceneEntity)
                return entityUUID != UUID(0);
            if (kind == InspectorTargetKind::AssetEditor)
                return assetHandle != AssetHandle(0);
            return false;
        }

        bool operator==(const InspectorTarget &other) const
        {
            return kind == other.kind
                && entityUUID == other.entityUUID
                && assetHandle == other.assetHandle;
        }

        bool operator!=(const InspectorTarget &other) const
        {
            return !(*this == other);
        }

        static InspectorTarget ForEntity(UUID uuid)
        {
            InspectorTarget t;
            t.kind = uuid != UUID(0) ? InspectorTargetKind::SceneEntity : InspectorTargetKind::None;
            t.entityUUID = uuid;
            return t;
        }

        static InspectorTarget ForAsset(AssetHandle handle)
        {
            InspectorTarget t;
            t.kind = handle != AssetHandle(0) ? InspectorTargetKind::AssetEditor : InspectorTargetKind::None;
            t.assetHandle = handle;
            return t;
        }
    };

    struct NodeVisual
    {
        const char *icon = ICON_LC_CIRCLE_DOT;
        glm::vec4 color = UI::GetTheme().mutedForeground;
    };

    NodeVisual GetComponentVisual(CompType type);
    NodeVisual GetComponentVisualByName(std::string_view name);
    NodeVisual GetEntityVisual(Entity entity, bool isOpen);
    size_t CountDescendantsRecursive(Scene *scene, Entity entity);
    bool IsEntityLockedPrefabChild(Scene *scene, EditorLayer *editorLayer, Entity entity);
    bool EntityHasCompType(Entity entity, CompType type);
    void AddComponentByType(Scene *scene, Entity entity, CompType type, const std::string &compName);

    // Per-InspectorPanel scratch & undo snapshot state so up to 10 concurrent Inspector
    // instances never collide on function-local static edit buffers.
    struct InspectorScratchState
    {
        TransformComponent transformBefore;
        UUID rotationEditEntity = UUID(0);
        glm::vec3 rotationEditEuler = glm::vec3(0.0f);
        bool rotationEditing = false;

        Sprite2DComponent sprite2DBefore;
        Circle2DComponent circle2DBefore;
        CameraComponent cameraBefore;

        bool focusAddComponentInput = true;
        char addComponentSearchBuffer[256] = {};
        std::string addComponentFilterResult;
    };

    struct InspectorContext
    {
        Scene *scene = nullptr;
        EditorLayer *editorLayer = nullptr;
        ScenePanel *scenePanel = nullptr;
        AssetEditorPanel *assetEditorPanel = nullptr;
        AssetManager *assetManager = nullptr;
        Entity entity;
        InspectorScratchState *scratch = nullptr;

        void DrawRevealAssetButton(AssetHandle handle, const char *uniqueId) const;

        void DrawAssetSlotWithThumbnail(
            const char *label,
            AssetHandle handle,
            const char *emptyLabel,
            const char *fallbackIcon,
            const glm::vec4 &accentColor,
            const std::function<void(AssetHandle)> &onDrop,
            const std::function<void()> &onClear,
            const char *clearTooltip,
            const char *uniqueSuffix) const;

        template<typename T, typename UIFunction>
        void RenderComponent(const std::string &name, UIFunction uiFunction, bool allowedToRemove = true)
        {
            if (!entity.IsValid() || !entity.HasComponent<T>())
                return;

            const auto &theme = UI::GetTheme();
            const float scale = std::max(UI::GetDpiScale(), 1.0f);
            const NodeVisual vis = GetComponentVisualByName(name);

            T &comp = entity.GetComponent<T>();
            UUID compID = comp.GetCompID();

            ImGui::PushID(static_cast<int>(compID));

            ImGuiStorage *storage = ImGui::GetStateStorage();
            const ImGuiID openId = ImGui::GetID("comp_open");
            bool open = storage->GetBool(openId, true);

            const float headerH = std::round(26.0f * scale);
            const float optsW = std::round(24.0f * scale);
            const float availW = ImGui::GetContentRegionAvail().x;
            const ImVec2 headerMin = ImGui::GetCursorScreenPos();
            const ImVec2 headerMax(headerMin.x + availW, headerMin.y + headerH);
            const float toggleW = std::max(40.0f, availW - optsW - 2.0f * scale);

            ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0.0f, 0.0f));
            const bool toggled = ImGui::InvisibleButton("##comp_toggle", ImVec2(toggleW, headerH));
            const bool headerHovered = ImGui::IsItemHovered();
            if (headerHovered)
                ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);

            if (toggled)
            {
                open = !open;
                storage->SetBool(openId, open);
            }

            ImGui::SameLine(0.0f, 2.0f * scale);
            if (UI::IconButton("##comp_opts", ICON_LC_ELLIPSIS, UI::ButtonVariant::Ghost, UI::ButtonSize::IconSm, "Component Options"))
            {
                UI::OpenPopupMenu("comp_settings");
            }
            ImGui::PopStyleVar();

            ImDrawList *dl = ImGui::GetWindowDrawList();
            dl->AddRectFilled(headerMin, headerMax, UI::ToU32(headerHovered ? theme.secondary : theme.inputBg));
            dl->AddRect(headerMin, headerMax, UI::ToU32(headerHovered ? theme.borderStrong : theme.border), 0.0f, 0, 1.0f);
            dl->AddRectFilled(headerMin, ImVec2(headerMin.x + 2.5f, headerMax.y), UI::ToU32(vis.color));

            float drawX = headerMin.x + std::round(8.0f * scale);
            const char *chevron = open ? ICON_LC_CHEVRON_DOWN : ICON_LC_CHEVRON_RIGHT;
            {
                UI::ScopedFont tinyFont(UI::FontVariant::Small);
                const ImVec2 chevSz = ImGui::CalcTextSize(chevron);
                dl->AddText(ImVec2(drawX, headerMin.y + std::round((headerH - chevSz.y) * 0.5f)), UI::ToU32(theme.mutedForeground), chevron);
                drawX += std::round(16.0f * scale);

                const ImVec2 icSz = ImGui::CalcTextSize(vis.icon);
                dl->AddText(ImVec2(drawX, headerMin.y + std::round((headerH - icSz.y) * 0.5f)), UI::ToU32(vis.color), vis.icon);
                drawX += std::round(20.0f * scale);
            }
            {
                UI::ScopedFont medFont(UI::FontVariant::Medium);
                const ImVec2 lblSz = ImGui::CalcTextSize(name.c_str());
                const ImVec4 clipRect(drawX, headerMin.y, headerMax.x - optsW - 4.0f, headerMax.y);
                dl->AddText(nullptr, 0.0f, ImVec2(drawX, headerMin.y + std::round((headerH - lblSz.y) * 0.5f)), UI::ToU32(theme.foreground), name.c_str(), nullptr, 0.0f, &clipRect);
            }

            bool componentRemoved = false;

            if (UI::BeginPopupMenu("comp_settings"))
            {
                UI::ContextMenuLabel(name.c_str());
                UI::ContextMenuSeparator();
                if (UI::ContextMenuItem("Remove Component", nullptr, ICON_LC_TRASH_2, true, allowedToRemove))
                    componentRemoved = true;
                UI::EndContextMenu();
            }

            if (open)
            {
                ImGui::Dummy(ImVec2(0.0f, 2.0f * scale));
                uiFunction();
                ImGui::Dummy(ImVec2(0.0f, 4.0f * scale));
            }
            else
            {
                ImGui::Dummy(ImVec2(0.0f, 2.0f * scale));
            }

            if (componentRemoved)
            {
                if (scene && !scene->IsRunning())
                {
                    CommandManager::ExecuteCommand(CreateScope<ComponentRemoveCommand<T>>(scene, entity.GetUUID(), entity.GetComponent<T>(), name));
                }
                else
                {
                    Entity mutableEntity = entity;
                    mutableEntity.RemoveComponent<T>();
                }
            }

            ImGui::PopID();
        }
    };
}

#endif
