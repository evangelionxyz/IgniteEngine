// Copyright (c) 2026 Evangelion Manuhutu | IGNITE STUDIO

#include "pch.hpp"
#include "inspector_panel.hpp"
#include "inspector_component_registry.hpp"
#include "editor_layer.hpp"
#include "panels/scene_panel.hpp"
#include "panels/asset_editor_panel.hpp"
#include "ignite/asset/asset_manager.hpp"
#include "ignite/scene/entity_rename_command.hpp"
#include "ignite/scene/scene_manager.hpp"
#include "ignite/core/string_utils.hpp"
#include "ext/editor_ui.hpp"

#include <algorithm>
#include <cstring>
#include <set>

namespace ignite
{
    InspectorPanel::InspectorPanel(const char *windowTitle, EditorLayer *editor)
        : IPanel(windowTitle, editor)
    {
    }

    InspectorPanel::~InspectorPanel()
    {
        if (m_EditorLayer)
        {
            m_EditorLayer->UnregisterInspectorPanel(this);
        }
    }

    void InspectorPanel::RenderToolbar(const std::string &contextLabel, const char *contextIcon, const glm::vec4 &contextColor)
    {
        const auto &theme = UI::GetTheme();
        const float scale = std::max(UI::GetDpiScale(), 1.0f);
        const float barH = std::round(26.0f * scale);
        const float btnW = std::round(24.0f * scale);
        const float gap = std::round(4.0f * scale);

        const float availW = ImGui::GetContentRegionAvail().x;
        const float labelW = std::max(60.0f, availW - (btnW * 2.0f + gap * 2.0f));

        const ImVec2 pillMin = ImGui::GetCursorScreenPos();
        const ImVec2 pillMax(pillMin.x + labelW, pillMin.y + barH);
        ImGui::Dummy(ImVec2(labelW, barH));

        ImDrawList *dl = ImGui::GetWindowDrawList();
        dl->AddRectFilled(pillMin, pillMax, UI::ToU32(m_IsLocked ? theme.secondary : theme.inputBg), 2.0f);
        dl->AddRect(pillMin, pillMax, UI::ToU32(m_IsLocked ? theme.primary : theme.border), 2.0f, 0, 1.0f);

        float x = pillMin.x + std::round(7.0f * scale);
        {
            UI::ScopedFont smallFont(UI::FontVariant::Small);
            const ImVec2 icSz = ImGui::CalcTextSize(contextIcon);
            dl->AddText(ImVec2(x, pillMin.y + std::round((barH - icSz.y) * 0.5f)), UI::ToU32(contextColor), contextIcon);
            x += icSz.x + std::round(6.0f * scale);

            const std::string text = m_IsLocked ? ("[Locked] " + contextLabel) : contextLabel;
            const ImVec2 txtSz = ImGui::CalcTextSize(text.c_str());
            const ImVec4 clip(x, pillMin.y, pillMax.x - 4.0f, pillMax.y);
            dl->AddText(nullptr, 0.0f, ImVec2(x, pillMin.y + std::round((barH - txtSz.y) * 0.5f)),
                UI::ToU32(m_IsLocked ? theme.foreground : theme.mutedForeground), text.c_str(), nullptr, 0.0f, &clip);
        }

        ImGui::SameLine(0.0f, gap);
        const char *lockIcon = m_IsLocked ? ICON_LC_LOCK : ICON_LC_LOCK_OPEN;
        const char *lockTip = m_IsLocked
            ? "Inspector is locked to this target (click to unlock and sync with active context)"
            : "Lock Inspector to keep this target when switching selection or editors";
        if (UI::IconButton("##inspector_lock", lockIcon,
            m_IsLocked ? UI::ButtonVariant::Primary : UI::ButtonVariant::Outline,
            UI::ButtonSize::IconSm, lockTip))
        {
            m_IsLocked = !m_IsLocked;
        }

        ImGui::SameLine(0.0f, gap);
        const bool canAddMore = m_EditorLayer && (m_EditorLayer->GetOpenInspectorCount() < kMaxInspectorPanels);
        ImGui::BeginDisabled(!canAddMore);
        if (UI::IconButton("##inspector_add", ICON_LC_PLUS, UI::ButtonVariant::Outline, UI::ButtonSize::IconSm,
            canAddMore ? "Open another Inspector panel (max 10)" : "Maximum of 10 Inspector panels reached"))
        {
            if (m_EditorLayer)
            {
                m_EditorLayer->QueueAddInspectorPanel();
            }
        }
        ImGui::EndDisabled();

        ImGui::Separator();
    }

    void InspectorPanel::RenderAddComponentPopup(Scene *scene, Entity selectedEntity)
    {
        const auto &theme = UI::GetTheme();
        const float scale = std::max(UI::GetDpiScale(), 1.0f);

        ImGui::PushStyleColor(ImGuiCol_PopupBg, UI::ToImVec4(theme.popover));
        ImGui::PushStyleColor(ImGuiCol_Border, UI::ToImVec4(theme.border));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(8.0f * scale, 8.0f * scale));
        ImGui::SetNextWindowSize(ImVec2(std::round(260.0f * scale), 0.0f), ImGuiCond_Always);
        if (ImGui::BeginPopup("##add_component_context", ImGuiWindowFlags_NoDecoration))
        {
            std::set<std::pair<std::string, CompType>> filteredCompName;

            if (m_Scratch.focusAddComponentInput)
            {
                ImGui::SetKeyboardFocusHere();
                m_Scratch.focusAddComponentInput = false;
            }

            UI::TextField(
                "##component_name",
                m_Scratch.addComponentSearchBuffer,
                sizeof(m_Scratch.addComponentSearchBuffer),
                "Search components...",
                ImVec2(-1.0f, std::round(26.0f * scale)),
                ICON_LC_SEARCH,
                true,
                ImGuiInputTextFlags_EscapeClearsAll | ImGuiInputTextFlags_NoHorizontalScroll);
            m_Scratch.addComponentFilterResult = std::string(m_Scratch.addComponentSearchBuffer);

            if (!m_Scratch.addComponentFilterResult.empty())
            {
                std::string search = stringutils::ToLower(m_Scratch.addComponentFilterResult);
                for (const auto &[strName, type] : s_ComponentsName)
                {
                    std::string nameLower = stringutils::ToLower(strName);
                    if (nameLower.find(search) != std::string::npos)
                    {
                        filteredCompName.insert({ strName, type });
                    }
                }
            }

            UI::ContextMenuSeparator();

            ImGui::BeginChildEx("##component_list", ImGui::GetCurrentWindow()->GetID("##component_list"),
                ImVec2(-1, std::round(240.0f * scale)), ImGuiChildFlags_None, ImGuiWindowFlags_None);

            auto renderCompChoice = [&](const std::string &strName, CompType type)
            {
                const NodeVisual compVis = GetComponentVisual(type);
                const bool alreadyPresent = EntityHasCompType(selectedEntity, type);
                if (UI::ContextMenuItem(strName.c_str(), alreadyPresent ? "Added" : nullptr, compVis.icon, false, !alreadyPresent, compVis.color))
                {
                    AddComponentByType(scene, Entity{ selectedEntity, scene }, type, strName);
                    m_Scratch.addComponentSearchBuffer[0] = '\0';
                    ImGui::CloseCurrentPopup();
                }
            };

            if (m_Scratch.addComponentFilterResult.empty())
            {
                for (const auto &[strName, type] : s_ComponentsName)
                {
                    renderCompChoice(strName, type);
                }
            }
            else
            {
                for (const auto &[strName, type] : filteredCompName)
                {
                    renderCompChoice(strName, type);
                }
            }

            ImGui::EndChild();
            ImGui::EndPopup();
        }
        else
        {
            m_Scratch.focusAddComponentInput = true;
        }
        ImGui::PopStyleVar();
        ImGui::PopStyleColor(2);
    }

    void InspectorPanel::RenderSceneEntityInspector(Scene *scene, Entity selectedEntity)
    {
        const auto &theme = UI::GetTheme();
        const float scale = std::max(UI::GetDpiScale(), 1.0f);
        UI::ScopedCompactInspector compactInspector;

        auto &idComp = selectedEntity.GetComponent<IDComponent>();
        const NodeVisual entityVis = GetEntityVisual(selectedEntity, true);
        const float headerH = std::round(26.0f * scale);

        {
            const ImVec2 badgeMin = ImGui::GetCursorScreenPos();
            const ImVec2 badgeMax(badgeMin.x + headerH, badgeMin.y + headerH);
            ImGui::Dummy(ImVec2(headerH, headerH));
            ImDrawList *dl = ImGui::GetWindowDrawList();
            dl->AddRectFilled(badgeMin, badgeMax, UI::ToU32(theme.secondary));
            dl->AddRect(badgeMin, badgeMax, UI::ToU32(theme.border), 0.0f, 0, 1.0f);
            {
                UI::ScopedFont smallFont(UI::FontVariant::Small);
                const ImVec2 icSz = ImGui::CalcTextSize(entityVis.icon);
                dl->AddText(
                    ImVec2(badgeMin.x + std::round((headerH - icSz.x) * 0.5f), badgeMin.y + std::round((headerH - icSz.y) * 0.5f)),
                    UI::ToU32(entityVis.color),
                    entityVis.icon);
            }
        }

        ImGui::SameLine(0.0f, 6.0f * scale);

        char buffer[255] = {};
        std::strncpy(buffer, idComp.name.c_str(), sizeof(buffer) - 1);
        const bool isFolderEntity = idComp.IsInType(EntityType_Folder);
        const float addBtnW = isFolderEntity ? 0.0f : std::round(66.0f * scale);
        const float nameFieldW = isFolderEntity
            ? -1.0f
            : std::max(60.0f, ImGui::GetContentRegionAvail().x - addBtnW - 6.0f * scale);

        const bool isLockedPrefabChild = IsEntityLockedPrefabChild(scene, m_EditorLayer, selectedEntity);

        if (isLockedPrefabChild)
        {
            ImGui::PushStyleColor(ImGuiCol_Text, UI::ToImVec4(UI::Accent::Prefab));
            ImGui::TextWrapped(ICON_LC_LOCK " Prefab child is locked. Open the Prefab asset or Unpack Prefab to modify.");
            ImGui::PopStyleColor();

            Entity prefabRoot = SceneManager::FindPrefabInstanceRoot(scene, selectedEntity);
            const AssetHandle prefabHandle = selectedEntity.HasComponent<PrefabComponent>()
                ? selectedEntity.GetComponent<PrefabComponent>().prefabHandle
                : (prefabRoot.IsValid() && prefabRoot.HasComponent<PrefabComponent>() ? prefabRoot.GetComponent<PrefabComponent>().prefabHandle : AssetHandle(0));

            if (prefabHandle != AssetHandle(0) && UI::Button("Open Prefab", UI::ButtonVariant::Secondary, UI::ButtonSize::Small, ImVec2(0.0f, 22.0f), ICON_LC_EXTERNAL_LINK))
            {
                if (m_EditorLayer)
                    m_EditorLayer->EnterPrefabIsolation(prefabHandle);
            }
            if (prefabRoot.IsValid())
            {
                if (prefabHandle != AssetHandle(0))
                    ImGui::SameLine(0.0f, 6.0f);
                if (UI::Button("Unpack Prefab", UI::ButtonVariant::Outline, UI::ButtonSize::Small, ImVec2(0.0f, 22.0f), ICON_LC_UNLINK))
                {
                    if (SceneManager::UnpackPrefab(scene, prefabRoot))
                    {
                        if (ScenePanel *sp = m_EditorLayer ? m_EditorLayer->GetScenePanel() : nullptr)
                            sp->SetSelectedEntity(selectedEntity);
                    }
                }
            }
            ImGui::Separator();
            ImGui::BeginDisabled();
        }

        if (UI::TextField("##label", buffer, sizeof(buffer), "Entity name...", ImVec2(nameFieldW, headerH), nullptr, false, ImGuiInputTextFlags_EnterReturnsTrue))
        {
            std::string oldName = idComp.name;
            std::string newName(buffer);
            if (!newName.empty() && newName != oldName)
            {
                CommandManager::ExecuteCommand(CreateScope<EntityRenameCommand>(scene, idComp.uuid, oldName, newName));
            }
        }

        if (isFolderEntity)
        {
            ImGui::Spacing();
            ImGui::SeparatorText("Folder");
            const size_t totalDescendants = CountDescendantsRecursive(scene, selectedEntity);
            ImGui::Text("Direct Children: %zu", idComp.children.size());
            ImGui::Text("Total Descendants: %zu", totalDescendants);
            ImGui::Spacing();
            if (UI::Button("Ungroup Children", UI::ButtonVariant::Outline, UI::ButtonSize::Small, ImVec2(-1.0f, headerH), ICON_LC_FOLDER_OUTPUT))
            {
                if (ScenePanel *sp = m_EditorLayer ? m_EditorLayer->GetScenePanel() : nullptr)
                    sp->RequestUngroupFolder(idComp.uuid);
            }
        }
        else
        {
            ImGui::SameLine(0.0f, 6.0f * scale);
            if (UI::Button("Add", UI::ButtonVariant::Primary, UI::ButtonSize::Small, ImVec2(addBtnW, headerH), ICON_LC_PLUS))
            {
                ImGui::OpenPopup("##add_component_context");
            }

            InspectorContext ctx;
            ctx.scene = scene;
            ctx.editorLayer = m_EditorLayer;
            ctx.scenePanel = m_EditorLayer ? m_EditorLayer->GetScenePanel() : nullptr;
            ctx.assetEditorPanel = m_EditorLayer ? m_EditorLayer->GetAssetEditorPanel() : nullptr;
            ctx.assetManager = AssetManager::GetInstance();
            ctx.entity = selectedEntity;
            ctx.scratch = &m_Scratch;

            InspectorComponentRegistry::Get().DrawAllComponents(ctx);

            RenderAddComponentPopup(scene, selectedEntity);
        }

        if (isLockedPrefabChild)
        {
            ImGui::EndDisabled();
        }
    }

    void InspectorPanel::OnGuiRender()
    {
        IGN_PROFILE_FUNCTION();

        m_InteractedWithAssetThisFrame = false;
        m_InteractedAssetHandle = AssetHandle(0);

        if (!m_IsOpen)
            return;

        if (!m_IsLocked && m_EditorLayer)
        {
            m_Target = m_EditorLayer->GetActiveInspectorTarget();
        }

        const auto &theme = UI::GetTheme();
        const float scale = std::max(UI::GetDpiScale(), 1.0f);

        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(8.0f * scale, 8.0f * scale));
        if (ImGui::Begin(m_WindowTitle.c_str(), &m_IsOpen))
        {
            m_IsFocused = ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows);
            m_IsHovered = ImGui::IsWindowHovered(ImGuiHoveredFlags_RootAndChildWindows);

            Scene *activeScene = m_EditorLayer ? m_EditorLayer->GetActiveScene().get() : nullptr;
            AssetEditorPanel *assetEditor = m_EditorLayer ? m_EditorLayer->GetAssetEditorPanel() : nullptr;

            // Compute context banner info
            std::string ctxLabel = "No Selection";
            const char *ctxIcon = ICON_LC_SLIDERS_HORIZONTAL;
            glm::vec4 ctxColor = theme.mutedForeground;

            Entity resolvedEntity;
            UI::AssetEditorData *resolvedAsset = nullptr;

            if (m_Target.kind == InspectorTargetKind::SceneEntity && activeScene && m_Target.entityUUID != UUID(0))
            {
                resolvedEntity = SceneManager::GetEntity(activeScene, m_Target.entityUUID);
                if (resolvedEntity.IsValid())
                {
                    const NodeVisual vis = GetEntityVisual(resolvedEntity, true);
                    ctxLabel = resolvedEntity.GetComponent<IDComponent>().name;
                    ctxIcon = vis.icon;
                    ctxColor = vis.color;
                }
                else
                {
                    ctxLabel = "Entity Unavailable";
                }
            }
            else if (m_Target.kind == InspectorTargetKind::AssetEditor && assetEditor && m_Target.assetHandle != AssetHandle(0))
            {
                resolvedAsset = assetEditor->FindAssetEditorData(m_Target.assetHandle);
                if (resolvedAsset)
                {
                    ctxLabel = std::string(AssetTypeToString(resolvedAsset->metadata.type)) + " : " + resolvedAsset->metadata.filepath.filename().string();
                    ctxIcon = ICON_LC_FILE_COG;
                    ctxColor = UI::Accent::Material;
                }
                else
                {
                    ctxLabel = "Asset Closed";
                }
            }

            RenderToolbar(ctxLabel, ctxIcon, ctxColor);

            if (m_Target.kind == InspectorTargetKind::SceneEntity)
            {
                if (resolvedEntity.IsValid())
                {
                    RenderSceneEntityInspector(activeScene, resolvedEntity);
                }
                else if (m_IsLocked)
                {
                    ImGui::Spacing();
                    ImGui::TextWrapped("Locked entity is no longer available in the active scene.");
                    ImGui::Spacing();
                    if (UI::Button("Unlock Inspector", UI::ButtonVariant::Secondary, UI::ButtonSize::Small, ImVec2(0.0f, 0.0f), ICON_LC_LOCK_OPEN))
                    {
                        m_IsLocked = false;
                    }
                }
                else
                {
                    ImGui::Spacing();
                    ImGui::TextDisabled("Select an entity or focus an asset editor to inspect.");
                }
            }
            else if (m_Target.kind == InspectorTargetKind::AssetEditor)
            {
                if (resolvedAsset && assetEditor)
                {
                    m_InteractedAssetHandle = m_Target.assetHandle;
                    bool interacted = false;
                    assetEditor->DrawAssetInspector(*resolvedAsset, interacted);
                    m_InteractedWithAssetThisFrame = interacted || m_IsFocused;
                }
                else if (m_IsLocked)
                {
                    ImGui::Spacing();
                    ImGui::TextWrapped("Locked asset editor has been closed.");
                    ImGui::Spacing();
                    if (UI::Button("Unlock Inspector", UI::ButtonVariant::Secondary, UI::ButtonSize::Small, ImVec2(0.0f, 0.0f), ICON_LC_LOCK_OPEN))
                    {
                        m_IsLocked = false;
                    }
                }
                else
                {
                    ImGui::Spacing();
                    ImGui::TextDisabled("Select an entity or focus an asset editor to inspect.");
                }
            }
            else
            {
                ImGui::Spacing();
                ImGui::TextDisabled("Select an entity in the Scene or focus an Asset Editor to inspect.");
            }
        }
        else
        {
            m_IsFocused = false;
            m_IsHovered = false;
        }
        ImGui::End();
        ImGui::PopStyleVar();
    }
}
