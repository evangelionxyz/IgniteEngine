// Copyright (c) 2026 Evangelion Manuhutu

#include "pch.hpp"
#include "scene_panel.hpp"
#include "panels/inspector/inspector_context.hpp"
#include "content_browser_panel.hpp"
#include "ignite/graphics/renderer/debug/debug_renderer.hpp"
#include "ignite/core/signal_bus.hpp"
#include "ignite/graphics/gi/gi_baker.hpp"
#include "editor_layer.hpp"
#include "ignite/audio/fmod_sound.hpp"
#include "ignite/audio/fmod_dsp.hpp"
#include "ignite/terrain/terrain_builder.hpp"
#include "ignite/core/application.hpp"
#include "ignite/core/input/event.hpp"
#include "ignite/core/input/input_system.hpp"
#include "ignite/core/input/key_event.hpp"
#include "ignite/core/input/mouse_event.hpp"
#include "ignite/core/input/joystick_event.hpp"
#include "ignite/graphics/texture.hpp"
#include "ignite/scene/icomponent.hpp"
#include "ignite/core/platform_utils.hpp"
#include "ignite/graphics/objects/mesh.hpp"
#include "ignite/graphics/objects/material_2d.hpp"
#include "ignite/graphics/font.hpp"
#include "ignite/graphics/window.hpp"
#include "ignite/imgui/imgui_layer.hpp"
#include "ignite/math/math.hpp"
#include "ignite/math/transform.hpp"
#include "ignite/math/frustum.hpp"
#include "ignite/scripting/script_engine.hpp"
#include "ignite/scripting/script_field.hpp"
#include "ignite/scripting/script_instance.hpp"
#include "ignite/scripting/lua/lua_script.hpp"
#include "ignite/scripting/lua/lua_script_runtime.hpp"
#include "ignite/animation/animator/animator_controller.hpp"
#include "ignite/asset/asset_importer.hpp"
#include "ignite/core/profiler/profiler.hpp"
#include "ignite/scene/entity.hpp"
#include "ignite/scene/prefab.hpp"
#include "ignite/scene/sprite_sheet.hpp"
#include "ignite/scene/entity_command_manager.hpp"
#include "ignite/scene/entity_destroy_command.hpp"
#include "ignite/scene/entity_rename_command.hpp"
#include "ignite/scene/entity_reparent_command.hpp"
#include "ignite/scene/component_property_command.hpp"
#include "ignite/globals/globals.hpp"

#include "ignite/physics/2d/physics_2d.hpp"
#include "ignite/physics/3d/jolt/jolt_physics.hpp"

#include "ext/imgui_orientation.hpp"
#include "ext/imgui_knobs.hpp"
#include "ext/editor_ui.hpp"

#include "states.hpp"

#include <glm/gtc/type_ptr.hpp>
#include <set>
#include <unordered_map>
#include <unordered_set>
#include <string>
#include <string_view>
#include <format>
#include <algorithm>
#include <ranges>
#include <cmath>

#ifdef _WIN32
#include <dwmapi.h>
#include <ShellScalingApi.h>
#pragma comment(lib, "Dwmapi.lib") // Link to DWM API
#pragma comment(lib, "shcore.lib")
#endif

namespace ignite
{
    namespace
    {
        void ComputeSharedGizmoPivotAndBounds(const ScenePanel *panel, const std::unordered_map<UUID, Entity> &selectedEntities, glm::vec3 &outPivot, AABB &outBounds)
        {
            outPivot = glm::vec3(0.0f);
            if (selectedEntities.empty())
            {
                outBounds = AABB(glm::vec3(0.0f), glm::vec3(1.0f));
                return;
            }

            for (Entity entity : selectedEntities | std::views::values)
            {
                outPivot += entity.GetTransform().world.translation;
            }
            outPivot /= static_cast<float>(selectedEntities.size());

            glm::vec3 boundsMin(std::numeric_limits<float>::max());
            glm::vec3 boundsMax(std::numeric_limits<float>::lowest());
            bool anyValid = false;

            for (Entity entity : selectedEntities | std::views::values)
            {
                const AABB localBounds = panel->ComputeEntityLocalBounds(entity);
                const glm::mat4 worldMat = entity.GetTransform().world.GetMatrix();
                for (int corner = 0; corner < 8; ++corner)
                {
                    const glm::vec3 localCorner(
                        (corner & 1) ? localBounds.max.x : localBounds.min.x,
                        (corner & 2) ? localBounds.max.y : localBounds.min.y,
                        (corner & 4) ? localBounds.max.z : localBounds.min.z);
                    const glm::vec3 relWorld = glm::vec3(worldMat * glm::vec4(localCorner, 1.0f)) - outPivot;
                    boundsMin = glm::min(boundsMin, relWorld);
                    boundsMax = glm::max(boundsMax, relWorld);
                    anyValid = true;
                }
            }

            if (!anyValid || glm::any(glm::lessThanEqual(boundsMax - boundsMin, glm::vec3(1e-4f))))
            {
                outBounds = AABB(glm::vec3(0.0f), glm::vec3(1.0f));
            }
            else
            {
                outBounds = AABB::FromMinMax(boundsMin, boundsMax);
            }
        }

        std::vector<UUID> FilterTopLevelUUIDs(Scene *scene, const std::vector<UUID> &inputUUIDs)
        {
            std::unordered_set<UUID> uuidSet(inputUUIDs.begin(), inputUUIDs.end());
            std::vector<UUID> result;
            result.reserve(inputUUIDs.size());

            for (UUID uuid : inputUUIDs)
            {
                Entity e = SceneManager::GetEntity(scene, uuid);
                if (!e.IsValid())
                    continue;

                bool hasSelectedAncestor = false;
                UUID curParent = e.GetComponent<IDComponent>().parent;
                while (curParent != UUID(0))
                {
                    if (uuidSet.contains(curParent))
                    {
                        hasSelectedAncestor = true;
                        break;
                    }
                    Entity parentEnt = SceneManager::GetEntity(scene, curParent);
                    if (!parentEnt.IsValid())
                        break;
                    curParent = parentEnt.GetComponent<IDComponent>().parent;
                }

                if (!hasSelectedAncestor && std::find(result.begin(), result.end(), uuid) == result.end())
                {
                    result.push_back(uuid);
                }
            }

            return result;
        }

        std::unordered_map<UUID, size_t> BuildHierarchyVisualOrderMap(Scene *scene)
        {
            std::unordered_map<UUID, size_t> orderMap;
            if (!scene)
                return orderMap;

            size_t nextIndex = 0;
            std::function<void(Entity)> visit = [&](Entity e)
            {
                if (!e.IsValid())
                    return;

                const IDComponent &id = e.GetComponent<IDComponent>();
                if (orderMap.contains(id.uuid))
                    return;

                orderMap[id.uuid] = nextIndex++;
                for (UUID childUUID : id.children)
                {
                    visit(SceneManager::GetEntity(scene, childUUID));
                }
            };

            for (UUID rootUUID : scene->rootEntityOrder)
            {
                visit(SceneManager::GetEntity(scene, rootUUID));
            }
            return orderMap;
        }

    }

    UUID ScenePanel::m_TrackingSelectedEntity = UUID(0);

    ScenePanel::ScenePanel(const char *windowTitle, EditorLayer *editor)
        : IPanel(windowTitle, editor)
        , m_SceneFocused(false)
        , m_Scene(nullptr)
        , m_SceneFocusCooldown(0)
    {
        Application* app = Application::GetInstance();

        const uint32_t width = app->GetCreateInfo().width;
        const uint32_t height = app->GetCreateInfo().height;

        m_EditorCamera = EditorCamera("ScenePanel-Editor Camera");

        m_EditorCamera.SetTarget(glm::vec3(0.0f));
        m_EditorCamera.SetDistance(24.0f);
        m_EditorCamera.yaw = glm::radians(45.0f);
        m_EditorCamera.pitch = glm::radians(25.0f);
        m_EditorCamera.farPlane = 1000.0f;

        m_EditorCamera.UpdateSphericalPosition();
        m_EditorCamera.UpdateView();
        m_EditorCamera.UpdateProjection(width, height);
        m_EditorCamera.SetNavigationMode(EditorCamera::NavigationMode::Fly);

        m_EditorCamera2D = m_EditorCamera;
        m_EditorCamera3D = m_EditorCamera;
        m_EditorCamera2D->SetNavigationMode(EditorCamera::NavigationMode::Mode2D);
        m_EditorCamera3D->SetNavigationMode(EditorCamera::NavigationMode::Fly);

        // Load icons
        TextureCreateInfo createInfo;
        createInfo.mipLevels = 1;
        createInfo.format = nri::Format::RGBA8_UNORM;
        createInfo.initialLayout = nri::Layout::SHADER_RESOURCE;
        createInfo.initialAccess = nri::AccessBits::SHADER_RESOURCE;
        createInfo.keepInitialState = true;
        createInfo.bindless = false;

        m_Icons["camera"] = Texture::Create("resources/ui/world/ic_world_camera.png", createInfo, nullptr);
        m_Icons["lighting"] = Texture::Create("resources/ui/world/ic_world_lighting.png", createInfo, nullptr);
    }

    ScenePanel::~ScenePanel()
    {
        if (m_EditorCameraMouseLocked)
        {
            m_EditorCameraMouseLocked = false;
            m_EditorCameraLockJustEngaged = false;
            InputSystem::ResetCursorState();
        }

        if (m_EditorLayer)
        {
            m_EditorLayer->m_ScenePanel = nullptr;
        }
    }

    void ScenePanel::SetActiveScene(Scene *scene)
    {
        if (m_Scene == scene)
            return;

        if (m_EditorCameraMouseLocked)
        {
            m_EditorCameraMouseLocked = false;
            m_EditorCameraLockJustEngaged = false;
            InputSystem::ResetCursorState();
        }

        m_Scene = scene;
        m_SelectedEntities.clear();
        m_TrackingSelectedEntity = UUID(0);
        m_RootEntities.clear();
        m_LastEntityCount = 0;
        m_HierarchyDirty = true;
        m_PendingHierarchyDrop.reset();
        m_PendingDeleteUUIDs.clear();
        m_PendingGroupSelectionInFolder = false;
        m_PendingUngroupFolderUUID = UUID(0);
        m_RenamingEntityUUID = UUID(0);
        m_FocusRenameInput = false;
        m_LastAutoExpandedSelection = UUID(0);

        // A scene swap can happen while a gizmo drag is active.
        // Drop those entity-specific interaction handles before the next panel
        // frame can resolve them against the new scene.
        m_Data.isGizmoManipulating = false;
        m_Data.isGizmoBeingUse = false;
        m_Gizmo.ResetInteraction();
        m_ViewportData.wantMouseDragging = false;
        m_SceneFocused = false;
    }

    int ScenePanel::GetMaxParentDepth(Entity entity)
    {
        int depth = 0;
        Entity current = entity;
        while (current.HasComponent<IDComponent>() && current.GetComponent<IDComponent>().parent != UUID(0))
        {
            current = SceneManager::GetEntity(m_Scene, current.GetComponent<IDComponent>().parent);
            depth++;
        }
        return depth;
    }

    void ScenePanel::SortHierarchy(std::vector<Entity>& entities)
    {
        std::sort(entities.begin(), entities.end(), [](Entity a, Entity b)
        {
            return a.GetComponent<IDComponent>().name < b.GetComponent<IDComponent>().name;
        });

        for (auto& entity : entities)
        {
            IDComponent& id = entity.GetComponent<IDComponent>();
            if (!id.children.empty())
            {
                std::vector<Entity> children;
                for (auto childUuid : id.children)
                    children.push_back(SceneManager::GetEntity(m_Scene, childUuid));

                SortHierarchy(children);

                id.children.clear();
                for (auto& child : children)
                    id.children.push_back(child.GetUUID());
            }
        }
    }

    void ScenePanel::OnGuiRender()
    {
        IGN_PROFILE_FUNCTION();

        if (m_Scene)
        {
            {
                IGN_PROFILE_SCOPE("ScenePanel::RenderHierarchy");
                RenderHierarchy();
            }
        }

        {
            IGN_PROFILE_SCOPE("ScenePanel::RenderSceneGameViewport");
            RenderSceneGameViewport();
        }

        {
            IGN_PROFILE_SCOPE("ScenePanel::RenderSceneEditViewport");
            RenderSceneEditViewport();
        }
    }

    void ScenePanel::OnUpdate(float deltaTime)
    {
        const bool hasSeparateGameplayView = m_EditorLayer && m_EditorLayer->GetState().gameplayViewportWindow && m_Data.sceneViewportGameplayVisible;
        if (m_Scene && (!m_Scene->IsPlaying() || (hasSeparateGameplayView && !m_SceneFocused)))
        {
            UpdateCameraInput(deltaTime);
        }
        else
        {
            m_EditorCamera.mouse.scroll = { 0, 0 };
            if (m_EditorCameraMouseLocked)
            {
                m_EditorCameraMouseLocked = false;
                m_EditorCameraLockJustEngaged = false;
                InputSystem::ResetCursorState();
            }
        }
    }

    void ScenePanel::RenderHierarchy()
    {
        IGN_PROFILE_FUNCTION();
        const auto &theme = UI::GetTheme();
        const float scale = std::max(UI::GetDpiScale(), 1.0f);

        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(8.0f * scale, 8.0f * scale));
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(6.0f * scale, 6.0f * scale));
        ImGui::Begin("Hierarchy");

        if (ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows) && m_EditorLayer && m_TrackingSelectedEntity != UUID(0))
        {
            m_EditorLayer->SetActiveInspectorEntity(m_TrackingSelectedEntity);
        }

        if (!m_Scene || !m_Scene->registry)
        {
            ImGui::End();
            ImGui::PopStyleVar(2);
            return;
        }

        auto assetManager = AssetManager::GetInstance();
        const size_t currentEntityCount = m_Scene->registry->storage<entt::entity>().size();
        if (m_HierarchyDirty || currentEntityCount != m_LastEntityCount || m_Scene != m_LastSyncedScene || (++m_HierarchySyncFrameCounter >= 60u))
        {
            SceneManager::SyncHierarchyOrder(m_Scene);
            m_HierarchyDirty = false;
            m_LastEntityCount = currentEntityCount;
            m_LastSyncedScene = m_Scene;
            m_HierarchySyncFrameCounter = 0;
        }

        // Matched-height toolbar: + Folder, + Entity popup, and Search filter
        const float barH = std::round(26.0f * scale);
        if (UI::Button("Folder", UI::ButtonVariant::Outline, UI::ButtonSize::Small, ImVec2(0.0f, barH), ICON_LC_FOLDER_PLUS))
        {
            Entity selected = GetSelectedEntity();
            Entity targetParent = (selected.IsValid() && selected.GetComponent<IDComponent>().IsInType(EntityType_Folder))
                ? selected
                : Entity{};
            CreateFolderInHierarchy(targetParent);
        }
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort))
        {
            ImGui::SetTooltip("Create a new Folder (nests under selected folder if any)");
        }

        ImGui::SameLine(0.0f, 4.0f * scale);
        if (UI::IconButton("##hier_create_btn", ICON_LC_PLUS, UI::ButtonVariant::Secondary, UI::ButtonSize::IconSm, "Create Entity"))
        {
            UI::OpenPopupMenu("##hier_toolbar_create_popup");
        }
        if (UI::BeginPopupMenu("##hier_toolbar_create_popup"))
        {
            UI::ContextMenuLabel("Create Entity");
            UI::ContextMenuSeparator();
            ScopedCommandTransaction tx("Create Entity");
            ShowEntityContextMenu();
            UI::EndContextMenu();
        }

        ImGui::SameLine(0.0f, 6.0f * scale);
        UI::TextField( "##hierarchy_search", m_HierarchySearchBuffer, sizeof(m_HierarchySearchBuffer), "Search hierarchy...",
            ImVec2(-1.0f, barH), ICON_LC_SEARCH, true, ImGuiInputTextFlags_EscapeClearsAll | ImGuiInputTextFlags_NoHorizontalScroll);

        // Keyboard shortcuts when Hierarchy is focused
        if (ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows) && !ImGui::GetIO().WantTextInput && !m_Scene->IsRunning())
        {
            if (ImGui::IsKeyPressed(ImGuiKey_F2, false))
            {
                if (Entity selected = GetSelectedEntity(); selected.IsValid() && !IsEntityLockedPrefabChild(m_Scene, m_EditorLayer, selected))
                {
                    m_RenamingEntityUUID = selected.GetUUID();
                    std::memset(m_RenameBuffer, 0, sizeof(m_RenameBuffer));
                    std::strncpy(m_RenameBuffer, selected.GetName().c_str(), sizeof(m_RenameBuffer) - 1);
                    m_FocusRenameInput = true;
                }
            }
            else if (ImGui::IsKeyPressed(ImGuiKey_Delete, false) && !m_SelectedEntities.empty())
            {
                m_PendingDeleteUUIDs.clear();
                for (UUID uuid : GetOrderedSelectedUUIDs())
                {
                    Entity candidate = SceneManager::GetEntity(m_Scene, uuid);
                    if (candidate.IsValid() && !IsEntityLockedPrefabChild(m_Scene, m_EditorLayer, candidate))
                    {
                        m_PendingDeleteUUIDs.push_back(uuid);
                    }
                }
            }
        }

        constexpr ImGuiTableFlags tableFlags = ImGuiTableFlags_ScrollY | ImGuiTableFlags_BordersOuter;

        ImGui::PushStyleColor(ImGuiCol_ChildBg, UI::ToImVec4(theme.card));
        ImGui::PushStyleColor(ImGuiCol_Border, UI::ToImVec4(theme.border));
        ImGui::PushStyleVar(ImGuiStyleVar_CellPadding, ImVec2(4.0f * scale, 1.0f * scale));
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(4.0f * scale, 1.0f * scale));
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(6.0f * scale, 3.0f * scale));

        if (ImGui::BeginTable("entity_hierarchy_table", 1, tableFlags))
        {
            ImGui::TableSetupColumn("Name", ImGuiTableColumnFlags_NoHide | ImGuiTableColumnFlags_NoReorder | ImGuiTableColumnFlags_WidthStretch);

            ImGui::TableNextRow();
            ImGui::TableNextColumn();

            const auto sceneName = m_EditorLayer->IsInPrefabIsolation() ? "Prefab" : assetManager->GetAssetDisplayName(m_Scene->handle);
            const std::string rootLabel = std::string("     ") + sceneName;
            const ImGuiTreeNodeFlags treeFlags = ImGuiTreeNodeFlags_OpenOnDoubleClick | ImGuiTreeNodeFlags_SpanAvailWidth
                | ImGuiTreeNodeFlags_OpenOnArrow | ImGuiTreeNodeFlags_LabelSpanAllColumns | ImGuiTreeNodeFlags_DefaultOpen;

            ImGui::PushStyleColor(ImGuiCol_Header, UI::ToImVec4(theme.secondary));
            ImGui::PushStyleColor(ImGuiCol_HeaderHovered, UI::ToImVec4(theme.secondaryHover));
            ImGui::PushStyleColor(ImGuiCol_HeaderActive, UI::ToImVec4(theme.secondaryActive));
            const bool sceneRootOpened = ImGui::TreeNodeEx(sceneName.c_str(), treeFlags, "%s", rootLabel.c_str());
            const ImVec2 sceneRectMin = ImGui::GetItemRectMin();
            const ImVec2 sceneRectMax = ImGui::GetItemRectMax();
            ImGui::PopStyleColor(3);

            {
                const float rowH = (std::max)(1.0f, sceneRectMax.y - sceneRectMin.y);
                const float iconX = sceneRectMin.x + ImGui::GetTreeNodeToLabelSpacing();
                const char *sceneIcon = m_EditorLayer->IsInPrefabIsolation() ? ICON_LC_PACKAGE : ICON_LC_LAYERS;
                const glm::vec4 sceneIconCol = m_EditorLayer->IsInPrefabIsolation() ? UI::Accent::Mesh : UI::Accent::Environment;
                {
                    UI::ScopedFont smallFont(UI::FontVariant::Small);
                    const ImVec2 icSz = ImGui::CalcTextSize(sceneIcon);
                    ImGui::GetWindowDrawList()->AddText(
                        ImVec2(iconX, sceneRectMin.y + std::round((rowH - icSz.y) * 0.5f)),
                        UI::ToU32(sceneIconCol),
                        sceneIcon);
                }
            }

            if (sceneRootOpened)
            {
                auto acceptRootDrop = [&]()
                {
                    if (ImGui::BeginDragDropTarget())
                    {
                        if (const ImGuiPayload *payload = ImGui::AcceptDragDropPayload(DND_PAYLOAD_ENTITY_SOURCE_ITEM))
                        {
                            const size_t count = payload->DataSize / sizeof(UUID);
                            const auto droppedUUIDs = static_cast<const UUID *>(payload->Data);
                            PendingHierarchyDrop drop;
                            drop.sourceUUIDs.assign(droppedUUIDs, droppedUUIDs + count);
                            drop.targetUUID = UUID(0);
                            drop.position = HierarchyDropPosition::Inside;
                            drop.toRoot = true;
                            m_PendingHierarchyDrop = std::move(drop);
                        }
                        else if (const ImGuiPayload *payload = ImGui::AcceptDragDropPayload(DND_PAYLOAD_CONTENT_BROWSER_ITEM))
                        {
                            if (payload->DataSize == sizeof(AssetHandle))
                            {
                                AssetHandle handle = *static_cast<const AssetHandle *>(payload->Data);
                                AssetMetaData metadata = assetManager->GetMetaData(handle);
                                if (metadata.type == AssetType::Prefab)
                                {
                                    Ref<Prefab> prefab = assetManager->GetAsset<Prefab>(handle);
                                    if (prefab)
                                    {
                                        Entity instantiated = SceneManager::InstantiatePrefab(m_Scene, prefab);
                                        if (instantiated.IsValid())
                                        {
                                            if (!m_Scene->IsRunning())
                                            {
                                                CommandManager::AddCommand(CreateScope<EntityCreateCommand>(m_Scene, instantiated, "Instantiate Prefab"));
                                            }
                                            SetSelectedEntity(instantiated);
                                        }
                                    }
                                }
                                else if (metadata.type == AssetType::StaticMesh || metadata.type == AssetType::SkeletalMesh)
                                {
                                    Ref<Mesh> meshAsset = assetManager->GetAsset<Mesh>(handle);
                                    Entity spawned;
                                    if (meshAsset && meshAsset->GetPrefabHandle() != AssetHandle(0))
                                    {
                                        if (Ref<Prefab> prefab = assetManager->GetAsset<Prefab>(meshAsset->GetPrefabHandle()))
                                        {
                                            spawned = SceneManager::InstantiatePrefab(m_Scene, prefab);
                                        }
                                    }

                                    if (!spawned.IsValid())
                                    {
                                        const std::string meshName = assetManager->GetAssetDisplayName(handle);
                                        spawned = SceneManager::CreateMesh(m_Scene, meshName.empty() ? "Mesh" : meshName);
                                        if (metadata.type == AssetType::StaticMesh)
                                        {
                                            spawned.AddOrReplaceComponent<StaticMeshComponent>().handle = handle;
                                        }
                                        else
                                        {
                                            spawned.AddOrReplaceComponent<SkeletalMeshComponent>().handle = handle;
                                        }
                                    }

                                    if (spawned.IsValid())
                                    {
                                        if (!m_Scene->IsRunning())
                                        {
                                            CommandManager::AddCommand(CreateScope<EntityCreateCommand>(m_Scene, spawned, "Drop Mesh"));
                                        }
                                        SetSelectedEntity(spawned);
                                    }
                                }
                            }
                        }

                        ImGui::EndDragDropTarget();
                    }
                };

                acceptRootDrop();

                const std::string filterLower = stringutils::ToLower(std::string(m_HierarchySearchBuffer));

                const auto &rootOrder = m_Scene->rootEntityOrder;
                for (size_t i = 0; i < rootOrder.size(); ++i)
                {
                    Entity entity = SceneManager::GetEntity(m_Scene, rootOrder[i]);
                    if (entity.IsValid() && MatchesHierarchyFilter(entity, filterLower))
                    {
                        RenderEntityNode(entity, filterLower);
                    }
                }

                // Only trigger one-shot auto-expansion when selection changes so folders remain collapsible.
                m_LastAutoExpandedSelection = m_TrackingSelectedEntity;

                // Extra root drop zone at the bottom of the hierarchy list
                ImGui::Dummy(ImVec2(-1.0f, 36.0f));
                acceptRootDrop();

                ImGui::TreePop();
            }

            // Context menu on empty hierarchy area
            if (UI::BeginWindowContextMenu("create_entity_context", ImGuiPopupFlags_MouseButtonRight | ImGuiPopupFlags_NoOpenOverItems))
            {
                UI::ContextMenuLabel("Hierarchy");
                UI::ContextMenuSeparator();
                if (UI::ContextMenuItem("Folder", nullptr, ICON_LC_FOLDER_PLUS, false, true, UI::Accent::Folder))
                {
                    ScopedCommandTransaction tx("Create Folder");
                    CreateFolderInHierarchy({});
                }
                UI::ContextMenuSeparator();
                {
                    ScopedCommandTransaction tx("Create Entity");
                    ShowEntityContextMenu();
                }
                UI::EndContextMenu();
            }

            ImGui::EndTable();
        }

        ImGui::PopStyleVar(3);
        ImGui::PopStyleColor(2);

        // Deferred hierarchy modifications executed safely outside tree iteration
        if (m_PendingHierarchyDrop.has_value())
        {
            const PendingHierarchyDrop drop = *m_PendingHierarchyDrop;
            m_PendingHierarchyDrop.reset();

            std::vector<UUID> draggedTopLevel = FilterTopLevelUUIDs(m_Scene, drop.sourceUUIDs);
            const auto visualOrder = BuildHierarchyVisualOrderMap(m_Scene);
            std::stable_sort(draggedTopLevel.begin(), draggedTopLevel.end(), [&visualOrder](UUID a, UUID b)
            {
                const auto itA = visualOrder.find(a);
                const auto itB = visualOrder.find(b);
                const size_t ordA = itA != visualOrder.end() ? itA->second : (std::numeric_limits<size_t>::max)();
                const size_t ordB = itB != visualOrder.end() ? itB->second : (std::numeric_limits<size_t>::max)();
                return ordA < ordB;
            });

            std::vector<HierarchyMoveEntry> moveEntries;
            if (drop.toRoot)
            {
                for (UUID srcUUID : draggedTopLevel)
                {
                    Entity srcEntity = SceneManager::GetEntity(m_Scene, srcUUID);
                    if (!srcEntity.IsValid() || IsEntityLockedPrefabChild(m_Scene, m_EditorLayer, srcEntity))
                        continue;

                    const UUID oldParent = srcEntity.GetComponent<IDComponent>().parent;
                    const size_t oldIndex = SceneManager::GetSiblingIndex(m_Scene, srcUUID);
                    if (SceneManager::MoveEntity(m_Scene, srcUUID, UUID(0), (std::numeric_limits<size_t>::max)()))
                    {
                        const size_t newIndex = SceneManager::GetSiblingIndex(m_Scene, srcUUID);
                        if (oldParent != UUID(0) || oldIndex != newIndex)
                        {
                            moveEntries.push_back({ srcUUID, oldParent, oldIndex, UUID(0), newIndex });
                        }
                    }
                }
            }
            else if (drop.targetUUID != UUID(0))
            {
                Entity targetEntity = SceneManager::GetEntity(m_Scene, drop.targetUUID);
                if (targetEntity.IsValid() && !IsEntityLockedPrefabChild(m_Scene, m_EditorLayer, targetEntity))
                {
                    UUID prevAnchor = drop.targetUUID;
                    HierarchyDropPosition curPos = drop.position;
                    for (size_t idx = 0; idx < draggedTopLevel.size(); ++idx)
                    {
                        const UUID srcUUID = draggedTopLevel[idx];
                        if (srcUUID == drop.targetUUID || SceneManager::IsParent(m_Scene, drop.targetUUID, srcUUID))
                            continue;

                        Entity srcEntity = SceneManager::GetEntity(m_Scene, srcUUID);
                        if (!srcEntity.IsValid() || IsEntityLockedPrefabChild(m_Scene, m_EditorLayer, srcEntity))
                            continue;

                        const UUID oldParent = srcEntity.GetComponent<IDComponent>().parent;
                        const size_t oldIndex = SceneManager::GetSiblingIndex(m_Scene, srcUUID);

                        bool moved = false;
                        if (curPos == HierarchyDropPosition::Below && idx > 0)
                        {
                            moved = SceneManager::ReorderRelativeTo(m_Scene, srcUUID, prevAnchor, HierarchyDropPosition::Below);
                        }
                        else if (curPos == HierarchyDropPosition::Above && idx > 0)
                        {
                            moved = SceneManager::ReorderRelativeTo(m_Scene, srcUUID, prevAnchor, HierarchyDropPosition::Below);
                        }
                        else
                        {
                            moved = SceneManager::ReorderRelativeTo(m_Scene, srcUUID, drop.targetUUID, curPos);
                        }

                        if (moved)
                        {
                            const UUID newParent = srcEntity.GetComponent<IDComponent>().parent;
                            const size_t newIndex = SceneManager::GetSiblingIndex(m_Scene, srcUUID);
                            if (oldParent != newParent || oldIndex != newIndex)
                            {
                                moveEntries.push_back({ srcUUID, oldParent, oldIndex, newParent, newIndex });
                            }
                            prevAnchor = srcUUID;
                        }
                    }
                }
            }

            if (!moveEntries.empty() && !m_Scene->IsRunning())
            {
                const std::string cmdName = (moveEntries.size() > 1) ? "Reorder Entities" : "Reorder Entity";
                CommandManager::AddCommand(CreateScope<EntityHierarchyMoveCommand>(m_Scene, std::move(moveEntries), cmdName));
            }
            SetHierarchyDirty();
        }

        if (!m_PendingDeleteUUIDs.empty())
        {
            std::vector<UUID> toDelete = FilterTopLevelUUIDs(m_Scene, m_PendingDeleteUUIDs);
            m_PendingDeleteUUIDs.clear();

            if (!toDelete.empty())
            {
                ScopedCommandTransaction tx(toDelete.size() > 1 ? "Delete Entities" : "Delete Entity");
                ClearSelection(true);
                for (UUID uuid : toDelete)
                {
                    Entity e = SceneManager::GetEntity(m_Scene, uuid);
                    if (e.IsValid())
                    {
                        DestroyEntity(e);
                    }
                }
            }
        }

        if (m_PendingGroupSelectionInFolder)
        {
            m_PendingGroupSelectionInFolder = false;
            GroupSelectedEntitiesInFolder();
        }

        if (m_PendingUngroupFolderUUID != UUID(0))
        {
            const UUID folderUUID = m_PendingUngroupFolderUUID;
            m_PendingUngroupFolderUUID = UUID(0);

            Entity folderEntity = SceneManager::GetEntity(m_Scene, folderUUID);
            if (folderEntity.IsValid())
            {
                const IDComponent folderID = folderEntity.GetComponent<IDComponent>();
                const UUID targetParent = folderID.parent;
                const size_t folderIndex = SceneManager::GetSiblingIndex(m_Scene, folderUUID);

                ScopedCommandTransaction tx("Ungroup Folder");
                std::vector<HierarchyMoveEntry> moveEntries;
                size_t insertCursor = folderIndex + 1;
                for (UUID childUUID : folderID.children)
                {
                    Entity childEntity = SceneManager::GetEntity(m_Scene, childUUID);
                    if (!childEntity.IsValid())
                        continue;

                    const size_t oldIdx = SceneManager::GetSiblingIndex(m_Scene, childUUID);
                    if (SceneManager::MoveEntity(m_Scene, childUUID, targetParent, insertCursor))
                    {
                        const size_t newIdx = SceneManager::GetSiblingIndex(m_Scene, childUUID);
                        moveEntries.push_back({ childUUID, folderUUID, oldIdx, targetParent, newIdx });
                        insertCursor = newIdx + 1;
                    }
                }

                if (!moveEntries.empty() && !m_Scene->IsRunning())
                {
                    CommandManager::AddCommand(CreateScope<EntityHierarchyMoveCommand>(m_Scene, std::move(moveEntries), "Ungroup Folder Children"));
                }

                ClearSelection(true);
                DestroyEntity(folderEntity);
            }
        }

        ImGui::End();
        ImGui::PopStyleVar(2);
    }

    Entity ScenePanel::ShowEntityContextMenu()
    {
        Entity entity = {};
        if (UI::ContextMenuItem("Empty Entity", nullptr, ICON_LC_CIRCLE_DOT))
        {
            entity = SetSelectedEntity(SceneManager::CreateEmptyEntity(m_Scene, "Empty"));
        }
        if (UI::ContextMenuItem("Camera", nullptr, ICON_LC_CAMERA, false, true, UI::Accent::Camera))
        {
            entity = SetSelectedEntity(SceneManager::CreateCamera(m_Scene, "Camera"));
        }
        if (UI::ContextMenuItem("Widget", nullptr, ICON_LC_LAYOUT_TEMPLATE, false, true, UI::Accent::Widget))
        {
            entity = SetSelectedEntity(SceneManager::CreateEmptyEntity(m_Scene, "Widget"));
            if (entity.IsValid() && !entity.HasComponent<WidgetComponent>())
            {
                entity.AddComponent<WidgetComponent>();
            }
        }

        if (UI::ContextMenuBeginSubMenu("2D", ICON_LC_IMAGE, true, UI::Accent::Material))
        {
            if (UI::ContextMenuItem("Sprite", nullptr, ICON_LC_IMAGE, false, true, UI::Accent::Material))
            {
                entity = SetSelectedEntity(SceneManager::CreateSprite(m_Scene, "Sprite"));
            }
            if (UI::ContextMenuItem("Circle", nullptr, ICON_LC_CIRCLE, false, true, UI::Accent::Material))
            {
                entity = SetSelectedEntity(SceneManager::CreateCircle(m_Scene, "Circle"));
            }
            if (UI::ContextMenuItem("Point Light", nullptr, ICON_LC_LIGHTBULB, false, true, UI::Accent::Folder))
            {
                entity = SetSelectedEntity(SceneManager::CreatePointLight2D(m_Scene, "Point Light 2D"));
            }
            UI::ContextMenuEndSubMenu();
        }

        if (UI::ContextMenuBeginSubMenu("3D", ICON_LC_BOX, true, UI::Accent::Mesh))
        {
            if (UI::ContextMenuBeginSubMenu("Primitives", ICON_LC_BOXES, true, UI::Accent::Mesh))
            {
                if (UI::ContextMenuItem("Cube", nullptr, ICON_LC_BOX, false, true, UI::Accent::Mesh))
                    entity = SetSelectedEntity(SceneManager::CreatePrimitive(m_Scene, EMeshType::CUBE, "Cube"));
                if (UI::ContextMenuItem("Sphere", nullptr, ICON_LC_CIRCLE, false, true, UI::Accent::Mesh))
                    entity = SetSelectedEntity(SceneManager::CreatePrimitive(m_Scene, EMeshType::SPHERE, "Sphere"));
                if (UI::ContextMenuItem("Icosphere", nullptr, ICON_LC_GLOBE, false, true, UI::Accent::Mesh))
                    entity = SetSelectedEntity(SceneManager::CreatePrimitive(m_Scene, EMeshType::ICOSPHERE, "Icosphere"));
                if (UI::ContextMenuItem("Capsule", nullptr, ICON_LC_PILL, false, true, UI::Accent::Mesh))
                    entity = SetSelectedEntity(SceneManager::CreatePrimitive(m_Scene, EMeshType::CAPSULE, "Capsule"));
                if (UI::ContextMenuItem("Cylinder", nullptr, ICON_LC_CYLINDER, false, true, UI::Accent::Mesh))
                    entity = SetSelectedEntity(SceneManager::CreatePrimitive(m_Scene, EMeshType::CYLINDER, "Cylinder"));
                if (UI::ContextMenuItem("Plane", nullptr, ICON_LC_SQUARE, false, true, UI::Accent::Mesh))
                    entity = SetSelectedEntity(SceneManager::CreatePrimitive(m_Scene, EMeshType::PLANE, "Plane"));
                if (UI::ContextMenuItem("Cone", nullptr, ICON_LC_CONE, false, true, UI::Accent::Mesh))
                    entity = SetSelectedEntity(SceneManager::CreatePrimitive(m_Scene, EMeshType::CONE, "Cone"));
                if (UI::ContextMenuItem("Torus", nullptr, ICON_LC_TORUS, false, true, UI::Accent::Mesh))
                    entity = SetSelectedEntity(SceneManager::CreatePrimitive(m_Scene, EMeshType::TORUS, "Torus"));
                UI::ContextMenuEndSubMenu();
            }
            UI::ContextMenuSeparator();
            if (UI::ContextMenuItem("Skeletal Mesh", nullptr, ICON_LC_BONE, false, true, UI::Accent::Animation))
            {
                entity = SetSelectedEntity(SceneManager::CreateEmptyEntity(m_Scene, "Skeletal Mesh"));
                if (entity.IsValid() && !entity.HasComponent<SkeletalMeshComponent>())
                {
                    entity.AddComponent<SkeletalMeshComponent>();
                }
            }
            if (UI::ContextMenuItem("Static Mesh", nullptr, ICON_LC_BOX, false, true, UI::Accent::Mesh))
            {
                entity = SetSelectedEntity(SceneManager::CreateEmptyEntity(m_Scene, "Static Mesh"));
                if (entity.IsValid() && !entity.HasComponent<StaticMeshComponent>())
                {
                    entity.AddComponent<StaticMeshComponent>();
                }
            }
            UI::ContextMenuSeparator();
            if (UI::ContextMenuItem("Directional Light", nullptr, ICON_LC_SUN, false, true, UI::Accent::Folder))
            {
                entity = SetSelectedEntity(SceneManager::CreateEmptyEntity(m_Scene, "Directional Light"));
                if (entity.IsValid() && !entity.HasComponent<DirectionalLightComponent>())
                {
                    entity.AddComponent<DirectionalLightComponent>();
                }
            }
            if (UI::ContextMenuItem("Point Light", nullptr, ICON_LC_LIGHTBULB, false, true, UI::Accent::Folder))
            {
                entity = SetSelectedEntity(SceneManager::CreateEmptyEntity(m_Scene, "Point Light"));
                if (entity.IsValid() && !entity.HasComponent<PointLightComponent>())
                {
                    entity.AddComponent<PointLightComponent>();
                }
            }
            if (UI::ContextMenuItem("Spot Light", nullptr, ICON_LC_FLASHLIGHT, false, true, UI::Accent::Folder))
            {
                entity = SetSelectedEntity(SceneManager::CreateEmptyEntity(m_Scene, "Spot Light"));
                if (entity.IsValid() && !entity.HasComponent<SpotLightComponent>())
                {
                    entity.AddComponent<SpotLightComponent>();
                }
            }
            UI::ContextMenuSeparator();
            if (UI::ContextMenuItem("World Environment", nullptr, ICON_LC_GLOBE, false, true, UI::Accent::Environment))
            {
                entity = SetSelectedEntity(SceneManager::CreateWorldEnvironment(m_Scene, "World Environment"));
            }
            if (UI::ContextMenuItem("Irradiance Volume", nullptr, ICON_LC_BOXES, false, true, UI::Accent::Environment))
            {
                entity = SetSelectedEntity(SceneManager::CreateEmptyEntity(m_Scene, "Irradiance Volume"));
                if (entity.IsValid() && !entity.HasComponent<IrradianceVolumeComponent>())
                {
                    entity.AddComponent<IrradianceVolumeComponent>();
                }
            }
            if (UI::ContextMenuItem("Reflection Probe", nullptr, ICON_LC_RADAR, false, true, UI::Accent::Camera))
            {
                entity = SetSelectedEntity(SceneManager::CreateEmptyEntity(m_Scene, "Reflection Probe"));
                if (entity.IsValid() && !entity.HasComponent<ReflectionProbeComponent>())
                {
                    entity.AddComponent<ReflectionProbeComponent>();
                }
            }
            if (UI::ContextMenuItem("Terrain", nullptr, ICON_LC_MOUNTAIN, false, true, UI::Accent::Environment))
            {
                entity = SetSelectedEntity(SceneManager::CreateEmptyEntity(m_Scene, "Terrain"));
                if (entity.IsValid() && !entity.HasComponent<TerrainComponent>())
                {
                    entity.AddComponent<TerrainComponent>();
                }
            }
            if (UI::ContextMenuItem("Physics Joint", nullptr, ICON_LC_ANCHOR, false, true, UI::Accent::Physics))
            {
                entity = SetSelectedEntity(SceneManager::CreateEmptyEntity(m_Scene, "Physics Joint"));
                if (entity.IsValid())
                {
                    if (!entity.HasComponent<RigidbodyComponent>())
                        entity.AddComponent<RigidbodyComponent>();
                    if (!entity.HasComponent<PhysicsJointComponent>())
                        entity.AddComponent<PhysicsJointComponent>();
                }
            }
            UI::ContextMenuEndSubMenu();
        }

        if (UI::ContextMenuBeginSubMenu("Audio", ICON_LC_VOLUME_2, true, UI::Accent::Audio))
        {
            if (UI::ContextMenuItem("Audio Source", nullptr, ICON_LC_VOLUME_2, false, true, UI::Accent::Audio))
            {
                entity = SetSelectedEntity(SceneManager::CreateEmptyEntity(m_Scene, "Audio Source"));
                if (entity.IsValid() && !entity.HasComponent<AudioSourceComponent>())
                {
                    entity.AddComponent<AudioSourceComponent>();
                }
            }
            if (UI::ContextMenuItem("Audio Listener", nullptr, ICON_LC_HEADPHONES, false, true, UI::Accent::Audio))
            {
                entity = SetSelectedEntity(SceneManager::CreateEmptyEntity(m_Scene, "Audio Listener"));
                if (entity.IsValid() && !entity.HasComponent<AudioListenerComponent>())
                {
                    entity.AddComponent<AudioListenerComponent>();
                }
            }
            UI::ContextMenuEndSubMenu();
        }

        if (UI::ContextMenuBeginSubMenu("Effects", ICON_LC_SPARKLES, true, UI::Accent::Audio))
        {
            if (UI::ContextMenuItem("Smoke Emitter", nullptr, ICON_LC_WIND, false, true, UI::Accent::Audio))
            {
                entity = SetSelectedEntity(SceneManager::CreateEmptyEntity(m_Scene, "Smoke Particle"));
                if (entity.IsValid() && !entity.HasComponent<ParticleSystemComponent>())
                {
                    auto &comp = entity.AddComponent<ParticleSystemComponent>();
                    comp.settings = ParticleEmitterSettings::CreateSmoke();
                }
            }
            if (UI::ContextMenuItem("Fire Emitter", nullptr, ICON_LC_FLAME, false, true, UI::Accent::Audio))
            {
                entity = SetSelectedEntity(SceneManager::CreateEmptyEntity(m_Scene, "Fire Particle"));
                if (entity.IsValid() && !entity.HasComponent<ParticleSystemComponent>())
                {
                    auto &comp = entity.AddComponent<ParticleSystemComponent>();
                    comp.settings = ParticleEmitterSettings::CreateFire();
                }
            }
            if (UI::ContextMenuItem("Spark Emitter", nullptr, ICON_LC_ZAP, false, true, UI::Accent::Folder))
            {
                entity = SetSelectedEntity(SceneManager::CreateEmptyEntity(m_Scene, "Spark Particle"));
                if (entity.IsValid() && !entity.HasComponent<ParticleSystemComponent>())
                {
                    auto &comp = entity.AddComponent<ParticleSystemComponent>();
                    comp.settings = ParticleEmitterSettings::CreateSpark();
                }
            }
            if (UI::ContextMenuItem("Particle System", nullptr, ICON_LC_SPARKLES, false, true, UI::Accent::Audio))
            {
                entity = SetSelectedEntity(SceneManager::CreateEmptyEntity(m_Scene, "Particle System"));
                if (entity.IsValid() && !entity.HasComponent<ParticleSystemComponent>())
                {
                    entity.AddComponent<ParticleSystemComponent>();
                }
            }
            UI::ContextMenuEndSubMenu();
        }

        if (entity.IsValid())
        {
            SetHierarchyDirty();
        }

        return entity;
    }

    bool ScenePanel::HasSelectedDescendant(Entity current) const
    {
        if (!current.IsValid())
            return false;

        const IDComponent &currentID = current.GetComponent<IDComponent>();
        for (size_t i = 0; i < currentID.children.size(); ++i)
        {
            const UUID childUuid = currentID.children[i];
            if (m_SelectedEntities.contains(childUuid))
                return true;

            Entity child = SceneManager::GetEntity(m_Scene, childUuid);
            if (child.IsValid() && HasSelectedDescendant(child))
                return true;
        }

        return false;
    }

    void ScenePanel::RenderEntityNode(Entity entity, const std::string &filterLower)
    {
        IGN_PROFILE_FUNCTION();
        if (!entity.IsValid())
        {
            return;
        }

        static UUID s_LastAutoScrolledTarget = UUID(0);
        if (m_TrackingSelectedEntity == UUID(0))
        {
            s_LastAutoScrolledTarget = UUID(0);
        }

        const auto &theme = UI::GetTheme();
        auto &idComp = entity.GetComponent<IDComponent>();
        bool isDeleting = false;
        const bool isPrefab = idComp.IsInType(EntityType_Prefab) || entity.HasComponent<PrefabComponent>();
        const bool isPrefabChild = SceneManager::IsPrefabChild(m_Scene, entity);
        const bool isLockedPrefabChild = IsEntityLockedPrefabChild(m_Scene, m_EditorLayer, entity);
        const bool isFolder = idComp.IsInType(EntityType_Folder);
        const bool isSelected = m_SelectedEntities.contains(entity.GetUUID());
        const bool isRenaming = !isLockedPrefabChild && (m_RenamingEntityUUID == idComp.uuid);
        const bool isEntityVisible = !entity.HasComponent<RenderingComponent>() || entity.GetComponent<RenderingComponent>().visible;

        if (m_TrackingSelectedEntity != UUID(0) && m_LastAutoExpandedSelection != m_TrackingSelectedEntity && HasSelectedDescendant(entity))
        {
            ImGui::SetNextItemOpen(true, ImGuiCond_Always);
        }

        ImGui::TableNextRow();
        ImGui::TableNextColumn();

        const ImGuiTreeNodeFlags flags = (isSelected ? ImGuiTreeNodeFlags_Selected : 0)
            | (!idComp.HasChild() ? ImGuiTreeNodeFlags_Leaf : 0)
            | ImGuiTreeNodeFlags_OpenOnDoubleClick | ImGuiTreeNodeFlags_SpanAvailWidth | ImGuiTreeNodeFlags_DefaultOpen
            | ImGuiTreeNodeFlags_OpenOnArrow | ImGuiTreeNodeFlags_LabelSpanAllColumns;

        const auto imguiPushId = static_cast<intptr_t>(static_cast<uint64_t>(static_cast<uint32_t>(entity)));
        ImGui::PushStyleColor(ImGuiCol_HeaderHovered, UI::ToImVec4(isPrefab ? UI::WithAlpha(UI::Accent::Prefab, 0.22f) : theme.secondary));
        ImGui::PushStyleColor(ImGuiCol_Header, UI::ToImVec4(isPrefab ? UI::WithAlpha(UI::Accent::Prefab, 0.30f) : theme.secondaryHover));
        ImGui::PushStyleColor(ImGuiCol_HeaderActive, UI::ToImVec4(isPrefab ? UI::WithAlpha(UI::Accent::Prefab, 0.38f) : theme.secondaryActive));

        std::string nodeLabel;
        if (isRenaming)
        {
            nodeLabel = fmt::format("##rename_node_{}", static_cast<uint64_t>(idComp.uuid));
        }
        else if (isFolder)
        {
            nodeLabel = fmt::format("     {}{}", idComp.name, idComp.children.empty() ? std::string() : fmt::format(" ({})", idComp.children.size()));
            ImGui::PushStyleColor(ImGuiCol_Text, UI::ToImVec4(UI::Accent::Folder));
        }
        else
        {
            nodeLabel = fmt::format("     {}", idComp.name);
            glm::vec4 textCol = isSelected
                ? (isPrefab ? UI::Accent::Prefab : theme.primary)
                : (isPrefab ? (isPrefabChild ? UI::WithAlpha(UI::Accent::Prefab, 0.85f) : UI::Accent::Prefab) : theme.foreground);
            if (!isEntityVisible)
            {
                textCol = UI::WithAlpha(textCol, 0.45f);
            }
            ImGui::PushStyleColor(ImGuiCol_Text, UI::ToImVec4(textCol));
        }

        const bool opened = ImGui::TreeNodeEx((void *)imguiPushId, flags, "%s", nodeLabel.c_str());

        if (!isRenaming)
        {
            ImGui::PopStyleColor();
        }

        const ImVec2 itemRectMin = ImGui::GetItemRectMin();
        const ImVec2 itemRectMax = ImGui::GetItemRectMax();

        if (isSelected && entity.GetUUID() == m_TrackingSelectedEntity && s_LastAutoScrolledTarget != m_TrackingSelectedEntity)
        {
            if (!ImGui::IsItemVisible())
            {
                ImGui::SetScrollHereY(0.5f);
            }
            s_LastAutoScrolledTarget = m_TrackingSelectedEntity;
        }

        ImGui::PopStyleColor(3);

        // Draw crisp left selection indicator bar and semantic colored Lucide icon
        if (!isRenaming)
        {
            ImDrawList *dl = ImGui::GetWindowDrawList();
            if (isSelected)
            {
                dl->AddRectFilled(
                    ImVec2(itemRectMin.x, itemRectMin.y + 1.0f),
                    ImVec2(itemRectMin.x + 2.0f, itemRectMax.y - 1.0f),
                    UI::ToU32(isPrefab ? UI::Accent::Prefab : theme.primary));
            }

            const NodeVisual vis = GetEntityVisual(entity, opened);
            const float rowHeight = (std::max)(1.0f, itemRectMax.y - itemRectMin.y);
            const float iconX = itemRectMin.x + ImGui::GetTreeNodeToLabelSpacing();
            const glm::vec4 iconCol = isEntityVisible ? vis.color : UI::WithAlpha(vis.color, 0.45f);
            {
                UI::ScopedFont smallFont(UI::FontVariant::Small);
                const ImVec2 icSz = ImGui::CalcTextSize(vis.icon);
                const float iconY = itemRectMin.y + std::round((rowHeight - icSz.y) * 0.5f);
                dl->AddText(ImVec2(iconX, iconY), UI::ToU32(iconCol), vis.icon);
            }
        }

        if (!m_Scene->IsRunning())
        {
            ImGui::PushID((int)imguiPushId);
            if (UI::BeginContextMenu(idComp.name.c_str()))
            {
                if (!isLockedPrefabChild && UI::ContextMenuBeginSubMenu("Create Child", ICON_LC_CIRCLE_PLUS, true, UI::Accent::Mesh))
                {
                    if (UI::ContextMenuItem("Folder", nullptr, ICON_LC_FOLDER_PLUS, false, true, UI::Accent::Folder))
                    {
                        ScopedCommandTransaction tx("Create Child Folder");
                        CreateFolderInHierarchy(entity);
                    }
                    UI::ContextMenuSeparator();

                    ScopedCommandTransaction tx("Create Child Entity");
                    if (const Entity e = ShowEntityContextMenu())
                    {
                        SceneManager::MoveEntity(m_Scene, e.GetUUID(), entity.GetUUID());
                        SetSelectedEntity(e);
                    }

                    UI::ContextMenuEndSubMenu();
                }

                if (isPrefab)
                {
                    Entity prefabRoot = SceneManager::FindPrefabInstanceRoot(m_Scene, entity);
                    if (!prefabRoot.IsValid())
                        prefabRoot = entity;

                    const AssetHandle prefabHandle = entity.HasComponent<PrefabComponent>()
                        ? entity.GetComponent<PrefabComponent>().prefabHandle
                        : (prefabRoot.HasComponent<PrefabComponent>() ? prefabRoot.GetComponent<PrefabComponent>().prefabHandle : AssetHandle(0));

                    if (prefabHandle != AssetHandle(0) && UI::ContextMenuItem("Open Prefab", nullptr, ICON_LC_EXTERNAL_LINK, false, true, UI::Accent::Prefab))
                    {
                        if (m_EditorLayer)
                            m_EditorLayer->EnterPrefabIsolation(prefabHandle);
                    }
                    if (!isLockedPrefabChild && UI::ContextMenuItem("Apply Changes to Prefab", nullptr, ICON_LC_CHECK, false, true, UI::Accent::Prefab))
                    {
                        SceneManager::ApplyPrefabChanges(prefabRoot, m_Scene, m_EditorLayer ? m_EditorLayer->GetActiveProject().get() : nullptr);
                    }
                    if (!isLockedPrefabChild && UI::ContextMenuItem("Unpack Prefab", nullptr, ICON_LC_UNLINK, false, true, UI::Accent::Prefab))
                    {
                        if (SceneManager::UnpackPrefab(m_Scene, prefabRoot))
                            SetSelectedEntity(prefabRoot);
                    }
                    UI::ContextMenuSeparator();
                }

                if (!isLockedPrefabChild && (entity.HasComponent<StaticMeshComponent>() || entity.HasComponent<SkeletalMeshComponent>()))
                {
                    bool canDecompose = false;
                    AssetManager *am = AssetManager::GetInstance();
                    if (entity.HasComponent<StaticMeshComponent>())
                    {
                        const auto &smc = entity.GetComponent<StaticMeshComponent>();
                        if (Ref<StaticMesh> sm = am ? am->GetAsset<StaticMesh>(smc.handle) : nullptr)
                        {
                            canDecompose = (sm->GetPrefabHandle() != AssetHandle(0)) || (sm->GetHierarchyNodes().size() > 1) || (sm->GetMeshInstances().size() > 1);
                        }
                    }
                    else if (entity.HasComponent<SkeletalMeshComponent>())
                    {
                        const auto &smc = entity.GetComponent<SkeletalMeshComponent>();
                        if (Ref<SkeletalMesh> sm = am ? am->GetAsset<SkeletalMesh>(smc.handle) : nullptr)
                        {
                            canDecompose = (sm->GetPrefabHandle() != AssetHandle(0)) || (sm->GetHierarchyNodes().size() > 1) || (sm->GetMeshInstances().size() > 1);
                        }
                    }

                    if (canDecompose && UI::ContextMenuItem("Extract / Decompose Mesh", nullptr, ICON_LC_LAYERS, false, true, UI::Accent::Mesh))
                    {
                        SceneManager::DecomposeMeshEntity(m_Scene, entity, m_EditorLayer ? m_EditorLayer->GetActiveProject().get() : nullptr);
                    }
                }

                if (!isLockedPrefabChild)
                {
                    UI::ContextMenuSeparator();

                    if (UI::ContextMenuItem("Rename", "F2", ICON_LC_PENCIL))
                    {
                        m_RenamingEntityUUID = idComp.uuid;
                        std::memset(m_RenameBuffer, 0, sizeof(m_RenameBuffer));
                        std::strncpy(m_RenameBuffer, idComp.name.c_str(), sizeof(m_RenameBuffer) - 1);
                        m_FocusRenameInput = true;
                    }

                    if (UI::ContextMenuItem("Duplicate", "Ctrl+D", ICON_LC_COPY, false, true, UI::Accent::Camera))
                    {
                        if (!m_SelectedEntities.contains(idComp.uuid))
                        {
                            SetSelectedEntity(entity);
                        }
                        DuplicateSelectedEntity();
                    }

                    if (UI::ContextMenuItem("Group Selected in New Folder", nullptr, ICON_LC_FOLDER_INPUT, false, true, UI::Accent::Folder))
                    {
                        if (!m_SelectedEntities.contains(idComp.uuid))
                        {
                            SetSelectedEntity(entity);
                        }
                        m_PendingGroupSelectionInFolder = true;
                    }

                    if (isFolder && UI::ContextMenuItem("Ungroup Children", nullptr, ICON_LC_FOLDER_OUTPUT, false, true, UI::Accent::Folder))
                    {
                        m_PendingUngroupFolderUUID = idComp.uuid;
                    }

                    UI::ContextMenuSeparator();

                    std::vector<UUID> deleteCandidates;
                    for (UUID cand : GetOrderedSelectedUUIDs())
                    {
                        Entity ce = SceneManager::GetEntity(m_Scene, cand);
                        if (ce.IsValid() && !IsEntityLockedPrefabChild(m_Scene, m_EditorLayer, ce))
                            deleteCandidates.push_back(cand);
                    }
                    if (std::find(deleteCandidates.begin(), deleteCandidates.end(), idComp.uuid) == deleteCandidates.end())
                    {
                        deleteCandidates.push_back(idComp.uuid);
                    }
                    const auto deletString = std::format("Delete ({})", deleteCandidates.size());
                    if (UI::ContextMenuItem(deletString.c_str(), "Del", ICON_LC_TRASH_2, true))
                    {
                        m_PendingDeleteUUIDs = std::move(deleteCandidates);
                        isDeleting = true;
                    }
                }

                UI::EndContextMenu();
            }
            ImGui::PopID();
        }

        if (!isDeleting && !isRenaming)
        {
            // drag and drop source
            if (!isLockedPrefabChild && ImGui::BeginDragDropSource())
            {
                std::vector<UUID> selectedUUIDs;
                selectedUUIDs.reserve(m_SelectedEntities.size() + 1);
                selectedUUIDs.push_back(entity.GetUUID());

                if (m_SelectedEntities.size() > 1)
                {
                    for (auto &[uuid, selectedEntity] : m_SelectedEntities)
                    {
                        if (selectedEntity.IsValid() && uuid != entity.GetUUID())
                            selectedUUIDs.push_back(uuid);
                    }
                }

                ImGui::SetDragDropPayload(DND_PAYLOAD_ENTITY_SOURCE_ITEM,
                    selectedUUIDs.data(),
                    selectedUUIDs.size() * sizeof(UUID));

                ImGui::BeginTooltip();
                if (selectedUUIDs.size() > 1)
                {
                    ImGui::Text("%s (+%zu more)", idComp.name.c_str(), selectedUUIDs.size() - 1);
                }
                else
                {
                    ImGui::Text("%s", idComp.name.c_str());
                }
                ImGui::EndTooltip();

                ImGui::EndDragDropSource();
            }

            // 3-zone target drop (Above / Inside / Below)
            if (!isLockedPrefabChild && ImGui::BeginDragDropTarget())
            {
                if (const ImGuiPayload *payload = ImGui::AcceptDragDropPayload(DND_PAYLOAD_ENTITY_SOURCE_ITEM,
                    ImGuiDragDropFlags_AcceptPeekOnly | ImGuiDragDropFlags_AcceptNoDrawDefaultRect))
                {
                    const float itemH = (std::max)(1.0f, itemRectMax.y - itemRectMin.y);
                    const float relY = (ImGui::GetMousePos().y - itemRectMin.y) / itemH;

                    HierarchyDropPosition dropPos = HierarchyDropPosition::Inside;
                    if (relY < 0.25f)
                        dropPos = HierarchyDropPosition::Above;
                    else if (relY > 0.75f)
                        dropPos = HierarchyDropPosition::Below;

                    ImDrawList *drawList = ImGui::GetWindowDrawList();
                    const ImU32 dropCol = UI::ToU32(UI::Accent::Camera);
                    if (dropPos == HierarchyDropPosition::Above)
                    {
                        drawList->AddLine(ImVec2(itemRectMin.x, itemRectMin.y), ImVec2(itemRectMax.x, itemRectMin.y), dropCol, 2.0f);
                    }
                    else if (dropPos == HierarchyDropPosition::Below)
                    {
                        drawList->AddLine(ImVec2(itemRectMin.x, itemRectMax.y), ImVec2(itemRectMax.x, itemRectMax.y), dropCol, 2.0f);
                    }
                    else
                    {
                        drawList->AddRectFilled(itemRectMin, itemRectMax, UI::ToU32(UI::WithAlpha(UI::Accent::Camera, 0.14f)));
                        drawList->AddRect(itemRectMin, itemRectMax, dropCol, 0.0f, 0, 1.5f);
                    }

                    if (payload->IsDelivery())
                    {
                        const size_t count = payload->DataSize / sizeof(UUID);
                        const auto droppedUUIDs = static_cast<const UUID *>(payload->Data);
                        PendingHierarchyDrop drop;
                        drop.sourceUUIDs.assign(droppedUUIDs, droppedUUIDs + count);
                        drop.targetUUID = idComp.uuid;
                        drop.position = dropPos;
                        drop.toRoot = false;
                        m_PendingHierarchyDrop = std::move(drop);
                    }
                }
                else if (const ImGuiPayload *payload = ImGui::AcceptDragDropPayload(DND_PAYLOAD_CONTENT_BROWSER_ITEM))
                {
                    if (payload->DataSize == sizeof(AssetHandle))
                    {
                        AssetHandle handle = *static_cast<const AssetHandle *>(payload->Data);
                        auto am = AssetManager::GetInstance();
                        AssetMetaData metadata = am ? am->GetMetaData(handle) : AssetMetaData();
                        if (metadata.type == AssetType::Prefab)
                        {
                            Ref<Prefab> prefab = am ? am->GetAsset<Prefab>(handle) : nullptr;
                            if (prefab)
                            {
                                Entity instantiated = SceneManager::InstantiatePrefab(m_Scene, prefab, entity);
                                if (instantiated.IsValid())
                                {
                                    if (!m_Scene->IsRunning())
                                    {
                                        CommandManager::AddCommand(CreateScope<EntityCreateCommand>(m_Scene, instantiated, "Instantiate Prefab"));
                                    }
                                    SetSelectedEntity(instantiated);
                                    SetHierarchyDirty();
                                }
                            }
                        }
                        else if (metadata.type == AssetType::StaticMesh || metadata.type == AssetType::SkeletalMesh)
                        {
                            Ref<Mesh> meshAsset = am ? am->GetAsset<Mesh>(handle) : nullptr;
                            Entity spawned;
                            if (meshAsset && meshAsset->GetPrefabHandle() != AssetHandle(0))
                            {
                                if (Ref<Prefab> prefab = am->GetAsset<Prefab>(meshAsset->GetPrefabHandle()))
                                {
                                    spawned = SceneManager::InstantiatePrefab(m_Scene, prefab, entity);
                                }
                            }
                            if (!spawned.IsValid())
                            {
                                const std::string meshName = am ? am->GetAssetDisplayName(handle) : "Mesh";
                                spawned = SceneManager::CreateMesh(m_Scene, meshName.empty() ? "Mesh" : meshName);
                                if (metadata.type == AssetType::StaticMesh)
                                    spawned.AddOrReplaceComponent<StaticMeshComponent>().handle = handle;
                                else
                                    spawned.AddOrReplaceComponent<SkeletalMeshComponent>().handle = handle;
                                SceneManager::AddChild(m_Scene, entity, spawned);
                            }
                            if (spawned.IsValid())
                            {
                                if (!m_Scene->IsRunning())
                                    CommandManager::AddCommand(CreateScope<EntityCreateCommand>(m_Scene, spawned, "Drop Mesh"));
                                SetSelectedEntity(spawned);
                                SetHierarchyDirty();
                            }
                        }
                        else if (metadata.type == AssetType::Material)
                        {
                            bool applied = false;
                            if (entity.HasComponent<StaticMeshComponent>())
                            {
                                auto &smc = entity.GetComponent<StaticMeshComponent>();
                                size_t slotCount = 1;
                                if (smc.handle != AssetHandle(0))
                                {
                                    if (Ref<StaticMesh> sm = am->GetAsset<StaticMesh>(smc.handle))
                                    {
                                        slotCount = std::max<size_t>(1, sm->GetMeshInstances().size());
                                    }
                                }
                                for (size_t i = 0; i < slotCount; ++i)
                                {
                                    smc.SetMaterialOverride(i, handle);
                                }
                                applied = true;
                            }
                            if (entity.HasComponent<SkeletalMeshComponent>())
                            {
                                auto &smc = entity.GetComponent<SkeletalMeshComponent>();
                                size_t slotCount = 1;
                                if (smc.handle != AssetHandle(0))
                                {
                                    if (Ref<SkeletalMesh> sm = am->GetAsset<SkeletalMesh>(smc.handle))
                                    {
                                        slotCount = std::max<size_t>(1, sm->GetMeshInstances().size());
                                    }
                                }
                                for (size_t i = 0; i < slotCount; ++i)
                                {
                                    smc.SetMaterialOverride(i, handle);
                                }
                                applied = true;
                            }
                            if (applied)
                            {
                                SetSelectedEntity(entity);
                            }
                        }
                    }
                }

                ImGui::EndDragDropTarget();
            }

            if (ImGui::IsItemHovered(ImGuiMouseButton_Left)
                && ImGui::IsMouseReleased(ImGuiMouseButton_Left)
                && !ImGui::IsMouseDragging(ImGuiMouseButton_Left)
                && !ImGui::IsItemToggledOpen())
            {
                SetSelectedEntity(entity);
            }
        }

        // Inline rename input overlay
        if (isRenaming)
        {
            ImGui::SameLine();
            if (m_FocusRenameInput)
            {
                ImGui::SetKeyboardFocusHere();
                m_FocusRenameInput = false;
            }
            ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x);
            const bool enterPressed = ImGui::InputText(
                "##inline_entity_rename",
                m_RenameBuffer,
                sizeof(m_RenameBuffer),
                ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_AutoSelectAll);
            const bool cancelPressed = ImGui::IsKeyPressed(ImGuiKey_Escape, false);
            const bool deactivated = ImGui::IsItemDeactivatedAfterEdit() || ImGui::IsItemDeactivated();

            if (cancelPressed)
            {
                m_RenamingEntityUUID = UUID(0);
            }
            else if (enterPressed || deactivated)
            {
                const std::string newName(m_RenameBuffer);
                if (!newName.empty() && newName != idComp.name)
                {
                    CommandManager::ExecuteCommand(CreateScope<EntityRenameCommand>(m_Scene, idComp.uuid, idComp.name, newName));
                }
                m_RenamingEntityUUID = UUID(0);
            }
        }

        if (opened)
        {
            if (!isDeleting)
            {
                const auto &children = entity.GetComponent<IDComponent>().children;
                for (size_t i = 0; i < children.size(); ++i)
                {
                    Entity childEntity = SceneManager::GetEntity(m_Scene, children[i]);
                    if (childEntity.IsValid() && MatchesHierarchyFilter(childEntity, filterLower))
                    {
                        RenderEntityNode(childEntity, filterLower);
                    }
                }
            }

            ImGui::TreePop();
        }
    }


    void ScenePanel::RenderSceneEditViewport()
    {
        IGN_PROFILE_FUNCTION();
        ImGuiWindowFlags windowFlags = ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse;

        if (m_Scene && m_Scene->IsDirty())
        {
            windowFlags |= ImGuiWindowFlags_UnsavedDocument;
        }

        m_IsFocused = false;
        m_IsHovered = false;

        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0.0f, 0.0f));
        m_Data.sceneViewportEditorVisible = ImGui::Begin("Viewport", nullptr, windowFlags);
        if (m_Data.sceneViewportEditorVisible)
        {
            if (auto activeSceneRenderer = m_Scene ? m_Scene->GetSceneRenderer() : nullptr)
            {
                // During Play (when no separate Game window is open), render to the Editor Viewport using the EditorPlayCamera.
                // When the separate Game viewport is open or during Stop/Simulate, keep the Editor Viewport on the EditorCamera.
                const bool hasSeparateGameplayView = m_EditorLayer && m_EditorLayer->GetState().gameplayViewportWindow && m_Data.sceneViewportGameplayVisible;
                ICamera *editorViewCamera = nullptr;
                if (m_Scene->IsPlaying() && !hasSeparateGameplayView)
                {
                    editorViewCamera = m_EditorLayer->GetEditorPlayCamera();
                }
                else
                {
                    editorViewCamera = (ICamera *)&m_EditorCamera;
                }

                auto target = activeSceneRenderer->GetRenderTarget(editorViewCamera);

                const ImGuiWindow *window = ImGui::GetCurrentWindow();

                m_IsFocused = ImGui::IsWindowFocused();
                m_IsHovered = ImGui::IsWindowHovered();

                // Calculating Scene Viewport location (0px edge-to-edge padding)
                const ImVec2 &canvasPos = ImGui::GetCursorScreenPos();
                const ImVec2 &canvasSize = ImGui::GetContentRegionAvail();

                globals::GEditor::EditorViewport.min = { canvasPos.x, canvasPos.y };
                globals::GEditor::EditorViewport.max = { canvasSize.x, canvasSize.y };

                // When not playing gameplay in this viewport (i.e. Edit or Simulate mode, or separate Game viewport),
                // allow EditorCamera mouse lock/hide and only reset cursor when EditorCamera is not locked.
                const bool isPlayOrSimulate = m_Scene->IsRunning();
                const bool isGameplayInEditorViewport = m_Scene->IsPlaying() && !hasSeparateGameplayView;
                const CursorMode activeCursorMode = InputSystem::GetCursorMode();
                const CursorMode requestedCursorMode = InputSystem::GetRequestedCursorMode();
                const bool cursorLockedOrHidden = (activeCursorMode == CursorMode::Disabled || activeCursorMode == CursorMode::Hidden);
                const bool scriptWantsMouseControl = (requestedCursorMode == CursorMode::Disabled || requestedCursorMode == CursorMode::Hidden);

                if (!isGameplayInEditorViewport)
                {
                    m_SceneFocused = false;
                    m_SceneFocusCooldown = 0;
                    if (!m_EditorCameraMouseLocked && (activeCursorMode != CursorMode::Normal || requestedCursorMode != CursorMode::Normal || InputSystem::IsCursorForceUnlocked()))
                    {
                        InputSystem::ResetCursorState();
                    }
                }
                else
                {
                    if (m_EditorCameraMouseLocked)
                    {
                        m_EditorCameraMouseLocked = false;
                        m_EditorCameraLockJustEngaged = false;
                        InputSystem::ResetCursorState();
                    }
                    if (m_SceneFocusCooldown > 0)
                    {
                        m_SceneFocusCooldown--;
                    }
                    m_SceneFocused = cursorLockedOrHidden && !InputSystem::IsCursorForceUnlocked();
                }

                // Mouse position in screen space
                const ImVec2 &mousePos = ImGui::GetMousePos();
                m_ViewportData.mousePos = { mousePos.x - canvasPos.x, mousePos.y - canvasPos.y };

                if (target)
                {
                    // Render scene texture edge-to-edge across the viewport
                    ImTextureID editorViewImage = UI::GetTextureID(target->compositeRT->GetColorAttachment(0));
                    ImGui::Image(editorViewImage, canvasSize);
                }

                bool imageHovered = ImGui::IsItemHovered();

                if (m_EditorLayer && m_EditorLayer->IsInPrefabIsolation())
                {
                    ImGui::SetCursorScreenPos(ImVec2(canvasPos.x + 12.0f, canvasPos.y + 12.0f));
                    if (UI::Button("Back to Scene", UI::ButtonVariant::Secondary, UI::ButtonSize::Small, ImVec2(0.0f, 26.0f), ICON_LC_ARROW_LEFT))
                    {
                        Application::SubmitToMainThread([editor = m_EditorLayer]()
                        {
                            if (editor && editor->IsInPrefabIsolation())
                                editor->ExitPrefabIsolation(true);
                        });
                    }
                    if (ImGui::IsItemHovered())
                        imageHovered = false;
                }

                const bool mouseDown = ImGui::IsMouseClicked(ImGuiMouseButton_Left);
                const bool mouseDoubleDown = ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left);

                ImDrawList *drawList = ImGui::GetWindowDrawList();

                if (isPlayOrSimulate && cursorLockedOrHidden)
                {
                    const char *bannerText = "SCENE FOCUSED - Shift + F1 to release";
                    UI::DrawBannerText(bannerText, { 124.0f, 200.0f });
                }

                // Click inside the viewport while playing/simulating to re-apply the game script's
                // requested cursor lock/hide mode (if not scripted, do nothing).
                if (!m_Data.sceneViewportGameplayVisible && isPlayOrSimulate && scriptWantsMouseControl
                    && (InputSystem::IsCursorForceUnlocked() || !m_SceneFocused) && m_SceneFocusCooldown == 0)
                {
                    if (imageHovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left))
                    {
                        m_SceneFocused = true;
                        m_SceneFocusCooldown = 10;
                        InputSystem::SetCursorForceUnlocked(false);
                    }
                }

                Entity clickedIconEntity = {};
                // Draw legacy ImGui editor icons only if engine-side world icons are disabled
                if (!m_Scene->IsPlaying() && !(activeSceneRenderer && activeSceneRenderer->sceneRenderSettings.showWorldIcons))
                {
                    glm::mat4 viewProjection = editorViewCamera->GetProjection() * editorViewCamera->GetView();
                    Rect viewportRect = { globals::GEditor::EditorViewport.min, globals::GEditor::EditorViewport.min + globals::GEditor::EditorViewport.max };

                    // Camera icons & frustum outlines
                    auto cameraViewReg = m_Scene->registry->view<TransformComponent, RenderingComponent, CameraComponent>();
                    for (entt::entity e : cameraViewReg)
                    {
                        const auto &[tr, rc] = m_Scene->registry->get<TransformComponent, RenderingComponent>(e);
                        if (!rc.visible)
                            continue;

                        const glm::mat4 world = tr.world.GetMatrix();
                        const glm::vec3 worldPos = glm::vec3(world[3]);

                        ImVec2 screenPos;
                        if (Math::ProjectWorldToScreen(worldPos, viewProjection, viewportRect, screenPos))
                        {
                            Ref<Texture> texture = m_Icons["camera"];
                            if (texture && texture->GetHandle())
                            {
                                const float size = 36.0f;
                                ImVec2 iconMin = { screenPos.x - size * 0.5f, screenPos.y - size * 0.5f };
                                ImVec2 iconMax = { screenPos.x + size * 0.5f, screenPos.y + size * 0.5f };
                                drawList->AddImage(UI::GetTextureID(texture), iconMin, iconMax);

                                if (imageHovered && (mouseDown || mouseDoubleDown) && !m_Gizmo.IsManipulating() && !m_Gizmo.IsHovered())
                                {
                                    if (mousePos.x >= iconMin.x && mousePos.x <= iconMax.x &&
                                        mousePos.y >= iconMin.y && mousePos.y <= iconMax.y)
                                    {
                                        clickedIconEntity = Entity{ e, m_Scene };
                                    }
                                }
                            }
                        }

                        auto &cc = m_Scene->registry->get<CameraComponent>(e);
                        if (cc.camera.GetAspectRatioPreset() != SceneCamera::AspectRatioPreset::Free)
                        {
                            glm::mat4 camViewProj = cc.camera.GetProjection() * glm::inverse(world);
                            Frustum frustum(camViewProj);
                            auto edges = frustum.GetEdges();
                            for (const auto &edge : edges)
                            {
                                ImVec2 screenStart, screenEnd;
                                if (Math::ProjectWorldToScreen(edge.first, viewProjection, viewportRect, screenStart)
                                    && Math::ProjectWorldToScreen(edge.second, viewProjection, viewportRect, screenEnd))
                                {
                                    drawList->AddLine(screenStart, screenEnd, IM_COL32(255, 255, 255, 128), 1.0f);
                                }
                            }
                        }
                    }

                    // Light icons & direction vectors
                    auto dirLightReg = m_Scene->registry->view<TransformComponent, RenderingComponent, DirectionalLightComponent>();
                    for (entt::entity e : dirLightReg)
                    {
                        const auto &[tr, rc] = m_Scene->registry->get<TransformComponent, RenderingComponent>(e);
                        if (!rc.visible)
                            continue;

                        auto &lc = m_Scene->registry->get<DirectionalLightComponent>(e);

                        const glm::mat4 world = tr.world.GetMatrix();
                        const glm::vec3 worldPos = glm::vec3(world[3]);

                        ImVec2 screenPos;
                        if (Math::ProjectWorldToScreen(worldPos, viewProjection, viewportRect, screenPos))
                        {
                            Ref<Texture> texture = m_Icons["lighting"];
                            if (texture && texture->GetHandle())
                            {
                                const float size = 36.0f;
                                ImVec2 iconMin = { screenPos.x - size * 0.5f, screenPos.y - size * 0.5f };
                                ImVec2 iconMax = { screenPos.x + size * 0.5f, screenPos.y + size * 0.5f };
                                ImU32 col = IM_COL32(
                                    static_cast<int>(lc.color.r * 255.0f),
                                    static_cast<int>(lc.color.g * 255.0f),
                                    static_cast<int>(lc.color.b * 255.0f),
                                    static_cast<int>(lc.color.a * 255.0f)
                                );
                                drawList->AddImage(UI::GetTextureID(texture), iconMin, iconMax, ImVec2(0.0f, 0.0f), ImVec2(1.0f, 1.0f), col);

                                if (imageHovered && (mouseDown || mouseDoubleDown) && !m_Gizmo.IsManipulating() && !m_Gizmo.IsHovered())
                                {
                                    if (mousePos.x >= iconMin.x && mousePos.x <= iconMax.x &&
                                        mousePos.y >= iconMin.y && mousePos.y <= iconMax.y)
                                    {
                                        clickedIconEntity = Entity{ e, m_Scene };
                                    }
                                }
                            }
                        }

                        const glm::vec3 direction = glm::normalize(tr.world.rotation * glm::vec3(0.0f, 0.0f, 1.0f));
                        ImVec2 screenStart, screenEnd;
                        if (Math::ProjectWorldToScreen(worldPos, viewProjection, viewportRect, screenStart)
                            && Math::ProjectWorldToScreen(worldPos - direction * 5.0f, viewProjection, viewportRect, screenEnd))
                        {
                            ImU32 col = IM_COL32(
                                static_cast<int>(lc.color.r * 255.0f),
                                static_cast<int>(lc.color.g * 255.0f),
                                static_cast<int>(lc.color.b * 255.0f),
                                static_cast<int>(lc.color.a * 255.0f)
                            );
                            drawList->AddLine(screenStart, screenEnd, col, 1.5f);
                        }
                    }
                }

                // UI Input
                if (activeSceneRenderer)
                {
                    const auto localMouseX = static_cast<uint32_t>(std::max(m_ViewportData.mousePos.x, 0.0f));
                    const auto localMouseY = static_cast<uint32_t>(std::max(m_ViewportData.mousePos.y, 0.0f));
                    activeSceneRenderer->SetEditorWidgetMousePosition(localMouseX, localMouseY, imageHovered);
                    activeSceneRenderer->SetCameraWidgetMousePosition(&m_EditorCamera, localMouseX, localMouseY, imageHovered);
                }

                // Terrain Brush Viewport Interaction (takes priority over ObjectID picking when active)
                bool terrainBrushConsumedClick = false;
                {
                    Entity selEntity = GetSelectedEntity();
                    const bool terrainToolActive = !m_Scene->IsPlaying()
                        && selEntity.IsValid()
                        && selEntity.HasComponent<TerrainComponent>()
                        && m_TerrainEditor.IsActive();

                    if (terrainToolActive && canvasSize.x > 0.0f && canvasSize.y > 0.0f)
                    {
                        auto &tc = selEntity.GetComponent<TerrainComponent>();
                        const glm::mat4 worldMat = selEntity.GetComponent<TransformComponent>().world.GetMatrix();

                        if (ImGui::IsKeyPressed(ImGuiKey_Escape))
                        {
                            if (m_TerrainEditor.IsStroking())
                                m_TerrainEditor.EndStroke(m_Scene, selEntity.GetUUID(), tc);
                            SetViewportMode(EditorViewportMode::Selection);
                        }
                        else
                        {
                            if (ImGui::IsKeyPressed(ImGuiKey_LeftBracket))
                                m_TerrainEditor.AdjustRadius(-std::max(0.5f, m_TerrainEditor.brush.radius * 0.15f));
                            if (ImGui::IsKeyPressed(ImGuiKey_RightBracket))
                                m_TerrainEditor.AdjustRadius(std::max(0.5f, m_TerrainEditor.brush.radius * 0.15f));
                            if (imageHovered && ImGui::GetIO().KeyCtrl && std::abs(ImGui::GetIO().MouseWheel) > 0.01f)
                                m_TerrainEditor.AdjustRadius(ImGui::GetIO().MouseWheel * std::max(0.5f, m_TerrainEditor.brush.radius * 0.15f));

                            const float ndcX = (m_ViewportData.mousePos.x / canvasSize.x) * 2.0f - 1.0f;
                            const float ndcY = 1.0f - (m_ViewportData.mousePos.y / canvasSize.y) * 2.0f;
                            const glm::mat4 invVP = glm::inverse(editorViewCamera->GetProjection() * editorViewCamera->GetView());
                            glm::vec4 nearW = invVP * glm::vec4(ndcX, ndcY, 0.0f, 1.0f);
                            glm::vec4 farW = invVP * glm::vec4(ndcX, ndcY, 1.0f, 1.0f);
                            nearW /= std::max(1e-6f, std::abs(nearW.w)) * (nearW.w < 0.0f ? -1.0f : 1.0f);
                            farW /= std::max(1e-6f, std::abs(farW.w)) * (farW.w < 0.0f ? -1.0f : 1.0f);

                            Ray worldRay;
                            worldRay.origin = glm::vec3(nearW);
                            worldRay.direction = glm::normalize(glm::vec3(farW - nearW));

                            m_TerrainEditor.UpdateHover(worldRay, tc, worldMat);

                            const bool rightCamDrag = ImGui::IsMouseDown(ImGuiMouseButton_Right);
                            if (imageHovered && !rightCamDrag && ImGui::IsMouseClicked(ImGuiMouseButton_Left))
                            {
                                m_TerrainEditor.BeginStroke(tc, worldMat);
                                terrainBrushConsumedClick = true;
                            }

                            if (m_TerrainEditor.IsStroking())
                            {
                                if (ImGui::IsMouseDown(ImGuiMouseButton_Left) && !rightCamDrag)
                                {
                                    const bool invert = ImGui::IsKeyDown(ImGuiKey_LeftShift) || ImGui::IsKeyDown(ImGuiKey_RightShift);
                                    m_TerrainEditor.ContinueStroke(tc, worldMat, Application::GetDeltaTime(), invert);
                                    terrainBrushConsumedClick = true;
                                }
                                else
                                {
                                    m_TerrainEditor.EndStroke(m_Scene, selEntity.GetUUID(), tc);
                                }
                            }

                            if (activeSceneRenderer)
                            {
                                activeSceneRenderer->SetTerrainBrushPreview(m_TerrainEditor.GetBrushPreview(tc, worldMat));
                            }
                        }
                    }
                    else
                    {
                        if (m_TerrainEditor.IsStroking() && selEntity.IsValid() && selEntity.HasComponent<TerrainComponent>())
                        {
                            m_TerrainEditor.EndStroke(m_Scene, selEntity.GetUUID(), selEntity.GetComponent<TerrainComponent>());
                        }
                        if (activeSceneRenderer)
                        {
                            activeSceneRenderer->SetTerrainBrushPreview(TerrainBrushPreview{});
                        }
                    }
                }

                // Mouse picking from viewport object-id attachment (on mouse down only)
                const bool altDownForOrbit = (m_EditorCamera.GetNavigationMode() == EditorCamera::NavigationMode::Fly)
                    && (InputSystem::IsModifierPressed(KeyMod::LeftAlt) || InputSystem::IsModifierPressed(KeyMod::RightAlt));
                if (!m_Scene->IsPlaying() && !terrainBrushConsumedClick && !altDownForOrbit)
                {
                    if (imageHovered && (mouseDown || mouseDoubleDown) && !m_Gizmo.IsManipulating() && !m_Gizmo.IsHovered())
                    {
                        if (clickedIconEntity.IsValid())
                        {
                            Entity targetSelection = clickedIconEntity;
                            if (!mouseDoubleDown && !ImGui::IsKeyDown(ImGuiKey_LeftShift))
                            {
                                const auto parent = clickedIconEntity.GetParentUUID();
                                if (parent != UUID(0))
                                {
                                    if (Entity parentEntity = SceneManager::GetEntity(m_Scene, parent);
                                        parentEntity.IsValid() && !parentEntity.GetComponent<IDComponent>().IsInType(EntityType_Folder))
                                    {
                                        targetSelection = parentEntity;
                                    }
                                }
                            }

                            if (targetSelection == GetSelectedEntity())
                            {
                                // If the target selection is already selected, and the user is not holding Shift, deselect it.
                                if (!m_EditorLayer->GetState().multiSelect)
                                {
                                    SetSelectedEntity(Entity{});
                                    SetGizmoOperation(GizmoOperation::NONE);
                                }
                            }
                            else
                            {
                                SetSelectedEntity(targetSelection);
                                if (m_Gizmo.GetOperation() != GizmoOperation::NONE)
                                {
                                    m_Data.blockGizmoUntilMouseRelease = true;
                                    m_Gizmo.ResetInteraction();
                                }
                            }
                        }
                        else // invalid entity
                        {
                            Ref<Texture> objectIdTexture = (target->msaaSampleCount > 1)
                                ? (target->objectIdResolveRT ? target->objectIdResolveRT->GetColorAttachment(0) : nullptr)
                                : target->sceneRT->GetColorAttachment(1);
                            if (objectIdTexture && objectIdTexture->GetHandle() && objectIdTexture->GetCreateInfo().sampleCount <= 1)
                            {
                                const int texWidth = objectIdTexture->GetWidth();
                                const int texHeight = objectIdTexture->GetHeight();

                                if (canvasSize.x > 0.0f && canvasSize.y > 0.0f && texWidth > 0 && texHeight > 0)
                                {
                                    const int pixelX = std::clamp(static_cast<int>((m_ViewportData.mousePos.x / canvasSize.x) * static_cast<float>(texWidth)), 0, texWidth - 1);
                                    const int pixelY = std::clamp(static_cast<int>((m_ViewportData.mousePos.y / canvasSize.y) * static_cast<float>(texHeight)), 0, texHeight - 1);

                                    const uint32_t pickedObjectId = objectIdTexture->ReadPixel(pixelX, pixelY);
                                    {
                                        Entity pickedEntity = {};
                                        if (pickedObjectId != 0xFFFFFFFFu)
                                        {
                                            m_Scene->registry->view<IDComponent>().each([&](const entt::entity e, const auto &id)
                                            {
                                                if (pickedEntity.IsValid())
                                                    return;

                                                const auto objectId = static_cast<uint32_t>(static_cast<uint64_t>(id.uuid));
                                                if (objectId == pickedObjectId)
                                                {
                                                    pickedEntity = Entity{ e, m_Scene };
                                                }
                                            });
                                        }

                                        if (pickedEntity.IsValid())
                                        {
                                            Entity targetSelection = pickedEntity;

                                            // Single click: prefer selecting the direct parent group first (skip Folders).
                                            // Double click: select the exact clicked entity.
                                            if (!mouseDoubleDown && !ImGui::IsKeyDown(ImGuiKey_LeftShift))
                                            {
                                                const auto parent = pickedEntity.GetParentUUID();
                                                if (parent != UUID(0))
                                                {
                                                    if (Entity parentEntity = SceneManager::GetEntity(m_Scene, parent);
                                                        parentEntity.IsValid() && !parentEntity.GetComponent<IDComponent>().IsInType(EntityType_Folder))
                                                    {
                                                        targetSelection = parentEntity;
                                                    }
                                                }
                                            }

                                            if (targetSelection == GetSelectedEntity())
                                            {
                                                // If the target selection is already selected, and the user is not holding Shift, deselect it.
                                                if (!m_EditorLayer->GetState().multiSelect)
                                                {
                                                    SetSelectedEntity(Entity{});
                                                    SetGizmoOperation(GizmoOperation::NONE);
                                                }
                                            }
                                            else
                                            {
                                                SetSelectedEntity(targetSelection);
                                                if (m_Gizmo.GetOperation() != GizmoOperation::NONE)
                                                {
                                                    m_Data.blockGizmoUntilMouseRelease = true;
                                                    m_Gizmo.ResetInteraction();
                                                }
                                            }
                                        }
                                        else if (!m_EditorLayer->GetState().multiSelect)
                                        {
                                            SetSelectedEntity(Entity{});
                                            SetGizmoOperation(GizmoOperation::NONE);
                                        }
                                    }
                                }
                            }
                        }
                    }

                    // Viewport drag and drop
                    // TODO: Implement drag drop for meshes
                    if (ImGui::BeginDragDropTarget())
                    {
                        if (const ImGuiPayload *payload = ImGui::AcceptDragDropPayload(DND_PAYLOAD_CONTENT_BROWSER_ITEM))
                        {
                            if (payload->DataSize == sizeof(AssetHandle))
                            {
                                auto *handle = static_cast<AssetHandle *>(payload->Data);
                                if (handle && *handle != AssetHandle(0))
                                {
                                    AssetMetaData metadata = AssetManager::GetInstance()->GetMetaData(*handle);
                                    if (metadata.type == AssetType::Scene)
                                    {
                                        const auto &filepath = m_EditorLayer->GetActiveProject()->GetProjectFilepath(metadata.filepath);
                                        Application::SubmitToMainThread([this, file = filepath]()
                                        {
                                            SignalBus::Emit<FileImportPayload>(
                                                FileImportPayload{
                                                    .type = ImportType::Open,
                                                    .status = FileStatus::Success,
                                                    .metadata = AssetMetaData(file, AssetType::Scene),
                                                    .userData = nullptr
                                                }
                                            );
                                        });
                                        // m_EditorLayer->OpenScene(filepath);
                                    }
                                    else if (metadata.type == AssetType::Prefab)
                                    {
                                        Ref<Prefab> prefab = AssetManager::GetInstance()->GetAsset<Prefab>(*handle);
                                        if (prefab)
                                        {
                                            Entity instantiated = Prefab::Instantiate(prefab, m_Scene);
                                            if (instantiated.IsValid())
                                            {
                                                if (!m_Scene->IsRunning())
                                                {
                                                    CommandManager::AddCommand(CreateScope<EntityCreateCommand>(m_Scene, instantiated, "Instantiate Prefab"));
                                                }
                                                SetSelectedEntity(instantiated);
                                            }
                                        }
                                    }
                                    else if (metadata.type == AssetType::StaticMesh || metadata.type == AssetType::SkeletalMesh)
                                    {
                                        AssetManager *am = AssetManager::GetInstance();
                                        Ref<Mesh> meshAsset = am ? am->GetAsset<Mesh>(*handle) : nullptr;
                                        Entity spawned;
                                        if (meshAsset && meshAsset->GetPrefabHandle() != AssetHandle(0))
                                        {
                                            if (Ref<Prefab> prefab = am->GetAsset<Prefab>(meshAsset->GetPrefabHandle()))
                                            {
                                                spawned = Prefab::Instantiate(prefab, m_Scene);
                                            }
                                        }
                                        if (!spawned.IsValid())
                                        {
                                            const std::string meshName = am ? am->GetAssetDisplayName(*handle) : "Mesh";
                                            spawned = SceneManager::CreateMesh(m_Scene, meshName.empty() ? "Mesh" : meshName);
                                            if (metadata.type == AssetType::StaticMesh)
                                                spawned.AddOrReplaceComponent<StaticMeshComponent>().handle = *handle;
                                            else
                                                spawned.AddOrReplaceComponent<SkeletalMeshComponent>().handle = *handle;
                                        }
                                        if (spawned.IsValid())
                                        {
                                            if (!m_Scene->IsRunning())
                                                CommandManager::AddCommand(CreateScope<EntityCreateCommand>(m_Scene, spawned, "Drop Mesh"));
                                            SetSelectedEntity(spawned);
                                        }
                                    }
                                    else if (metadata.type == AssetType::Material && target && target->sceneRT)
                                    {
                                        Ref<Texture> objectIdTexture = (target->msaaSampleCount > 1)
                                            ? (target->objectIdResolveRT ? target->objectIdResolveRT->GetColorAttachment(0) : nullptr)
                                            : target->sceneRT->GetColorAttachment(1);
                                        if (objectIdTexture && objectIdTexture->GetHandle() && objectIdTexture->GetCreateInfo().sampleCount <= 1)
                                        {
                                            const int texWidth = objectIdTexture->GetWidth();
                                            const int texHeight = objectIdTexture->GetHeight();
                                            if (canvasSize.x > 0.0f && canvasSize.y > 0.0f && texWidth > 0 && texHeight > 0)
                                            {
                                                const int pixelX = std::clamp(static_cast<int>((m_ViewportData.mousePos.x / canvasSize.x) * static_cast<float>(texWidth)), 0, texWidth - 1);
                                                const int pixelY = std::clamp(static_cast<int>((m_ViewportData.mousePos.y / canvasSize.y) * static_cast<float>(texHeight)), 0, texHeight - 1);
                                                const uint32_t pickedObjectId = objectIdTexture->ReadPixel(pixelX, pixelY);
                                                if (pickedObjectId != 0xFFFFFFFFu)
                                                {
                                                    Entity pickedEntity = {};
                                                    m_Scene->registry->view<IDComponent>().each([&](const entt::entity e, const auto &id)
                                                    {
                                                        if (pickedEntity.IsValid())
                                                            return;
                                                        if (static_cast<uint32_t>(static_cast<uint64_t>(id.uuid)) == pickedObjectId)
                                                        {
                                                            pickedEntity = Entity{ e, m_Scene };
                                                        }
                                                    });

                                                    if (pickedEntity.IsValid())
                                                    {
                                                        auto *am = AssetManager::GetInstance();
                                                        bool applied = false;
                                                        if (pickedEntity.HasComponent<StaticMeshComponent>())
                                                        {
                                                            auto &smc = pickedEntity.GetComponent<StaticMeshComponent>();
                                                            size_t slotCount = 1;
                                                            if (am && smc.handle != AssetHandle(0))
                                                            {
                                                                if (Ref<StaticMesh> sm = am->GetAsset<StaticMesh>(smc.handle))
                                                                    slotCount = std::max<size_t>(1, sm->GetMeshInstances().size());
                                                            }
                                                            for (size_t i = 0; i < slotCount; ++i)
                                                                smc.SetMaterialOverride(i, *handle);
                                                            applied = true;
                                                        }
                                                        if (pickedEntity.HasComponent<SkeletalMeshComponent>())
                                                        {
                                                            auto &smc = pickedEntity.GetComponent<SkeletalMeshComponent>();
                                                            size_t slotCount = 1;
                                                            if (am && smc.handle != AssetHandle(0))
                                                            {
                                                                if (Ref<SkeletalMesh> sm = am->GetAsset<SkeletalMesh>(smc.handle))
                                                                    slotCount = std::max<size_t>(1, sm->GetMeshInstances().size());
                                                            }
                                                            for (size_t i = 0; i < slotCount; ++i)
                                                                smc.SetMaterialOverride(i, *handle);
                                                            applied = true;
                                                        }
                                                        if (applied)
                                                        {
                                                            SetSelectedEntity(pickedEntity);
                                                        }
                                                    }
                                                }
                                            }
                                        }
                                    }
                                }
                            }
                        }

                        ImGui::EndDragDropTarget();
                    }

                    // Begin GIZMO Manipulation
                    auto view = m_EditorCamera.GetView();
                    auto &projection = m_EditorCamera.GetProjection();

                    // Draw orientation gizmo for both Perspective and 3D/2.5D Orthographic views (not Mode2D)
                    if (m_EditorCamera.GetNavigationMode() != EditorCamera::NavigationMode::Mode2D)
                    {
                        constexpr float orientationSize = 80.0f;
                        ImGuiOrientation::internal::config.mSize = orientationSize;

                        constexpr float orientationPadding = 25.0f;
                        ImGuiOrientation::config.axisLengthScale = 0.25f;
                        ImGuiOrientation::SetRect
                        (
                            globals::GEditor::EditorViewport.max.x + globals::GEditor::EditorViewport.min.x - orientationSize - orientationPadding,
                            globals::GEditor::EditorViewport.min.y + orientationPadding
                        );

                        if (ImGuiOrientation::DrawGizmo(ImGui::GetWindowDrawList(), (float *const)glm::value_ptr(view), glm::value_ptr(projection), 100.0f))
                        {
                            m_EditorCamera.SetOrientationFromView(view);
                            m_EditorCamera3D = m_EditorCamera;
                        }
                    }

                    // Setup gizmo
                    GizmoInfo gizmoInfo;
                    gizmoInfo.cameraView = view;
                    gizmoInfo.cameraProjection = projection;
                    gizmoInfo.cameraPosition = m_EditorCamera.position;
                    gizmoInfo.cameraForward = m_EditorCamera.GetForwardDirection();
                    gizmoInfo.cameraType = m_EditorCamera.projectionType;
                    gizmoInfo.viewRect = Rect(globals::GEditor::EditorViewport.min, globals::GEditor::EditorViewport.min + globals::GEditor::EditorViewport.max);
                    gizmoInfo.isSnapping = ImGui::GetIO().KeyCtrl;
                    switch (m_Gizmo.GetOperation())
                    {
                        default:
                        case GizmoOperation::TRANSLATE:
                            gizmoInfo.snapValue = m_ViewportData.snapValues[0];
                            break;
                        case GizmoOperation::ROTATE:
                            gizmoInfo.snapValue = m_ViewportData.snapValues[1];
                            break;
                        case GizmoOperation::SCALE:
                        case GizmoOperation::BOUND_SIZING_2D:
                        case GizmoOperation::BOUND_SIZING_3D:
                            gizmoInfo.snapValue = m_ViewportData.snapValues[2];
                            break;
                    }

                    m_Gizmo.SetInfo(gizmoInfo);

                    static std::unordered_map<UUID, TransformComponent> initialTransforms;
                    static glm::vec3 initialPivot(0.0f);
                    static AABB initialSharedBounds(glm::vec3(0.0f), glm::vec3(1.0f));

                    const bool wasManipulating = m_Data.isGizmoManipulating;
                    if (!wasManipulating && !m_SelectedEntities.empty())
                    {
                        initialTransforms.clear();
                        for (const auto &[uuid, entity] : m_SelectedEntities)
                        {
                            initialTransforms[uuid] = entity.GetTransform();
                        }
                        if (m_SelectedEntities.size() > 1)
                        {
                            ComputeSharedGizmoPivotAndBounds(this, m_SelectedEntities, initialPivot, initialSharedBounds);
                        }
                    }

                    bool isManipulatingNow = false;

                    if (m_Data.blockGizmoUntilMouseRelease)
                    {
                        if (ImGui::IsMouseReleased(ImGuiMouseButton_Left))
                        {
                            m_Data.blockGizmoUntilMouseRelease = false;
                        }
                        m_Data.isGizmoManipulating = false;
                        m_Data.isGizmoBeingUse = false;
                    }
                    else if (m_SelectedEntities.size() > 1)
                    {
                        glm::mat4 gizmoTransform = glm::translate(glm::mat4(1.0f), initialPivot);
                        glm::mat4 manipulatedTransform = gizmoTransform;

                        isManipulatingNow = m_Gizmo.Manipulate(manipulatedTransform, initialSharedBounds);
                        m_Data.isGizmoManipulating = isManipulatingNow;
                        m_Data.isGizmoBeingUse = isManipulatingNow || m_Gizmo.IsHovered();

                        if (isManipulatingNow)
                        {
                            const glm::mat4 gizmoDelta = glm::inverse(gizmoTransform) * manipulatedTransform;

                            glm::vec3 deltaTranslation, deltaScale, deltaRotation;
                            Math::DecomposeTransformEuler(gizmoDelta, deltaTranslation, deltaRotation, deltaScale);
                            const GizmoOperation op = m_Gizmo.GetOperation();
                            const bool applyScale = (op == GizmoOperation::SCALE || op == GizmoOperation::BOUND_SIZING_2D || op == GizmoOperation::BOUND_SIZING_3D);

                            const glm::mat4 toPivot = glm::translate(glm::mat4(1.0f), -initialPivot);
                            const glm::mat4 fromPivot = glm::translate(glm::mat4(1.0f), initialPivot);
                            const glm::mat4 noScaleDelta = Math::RemoveScale(gizmoDelta);

                            for (auto &[uuid, entity] : m_SelectedEntities)
                            {
                                auto itInit = initialTransforms.find(uuid);
                                if (itInit == initialTransforms.end())
                                    continue;

                                auto &tr = entity.GetTransform();
                                const auto &initialTransform = itInit->second;
                                const glm::mat4 initialWorldMatrix = initialTransform.world.GetMatrix();

                                const glm::vec3 newWorldPos = glm::vec3(fromPivot * gizmoDelta * toPivot * glm::vec4(initialTransform.world.translation, 1.0f));
                                glm::mat4 newWorldMatrix = fromPivot * noScaleDelta * toPivot * initialWorldMatrix;
                                newWorldMatrix[3] = glm::vec4(newWorldPos, 1.0f);

                                glm::vec3 newTranslation, newRotationEuler, newScale;
                                Math::DecomposeTransformEuler(newWorldMatrix, newTranslation, newRotationEuler, newScale);

                                if (entity.GetParentUUID() != UUID(0))
                                {
                                    Entity parent = SceneManager::GetEntity(m_Scene, entity.GetParentUUID());
                                    const auto &parentTr = parent.GetTransform();
                                    const glm::mat4 parentWorld = parentTr.world.GetMatrix();
                                    const glm::mat4 localMatrix = glm::inverse(parentWorld) * newWorldMatrix;

                                    glm::vec3 localTranslation, localEuler, localScale;
                                    Math::DecomposeTransformEuler(localMatrix, localTranslation, localEuler, localScale);
                                    tr.local.translation = localTranslation;
                                    tr.local.rotation = glm::quat(localEuler);
                                    tr.local.scale = applyScale ? (initialTransform.local.scale * deltaScale) : initialTransform.local.scale;
                                }
                                else
                                {
                                    tr.local.translation = newTranslation;
                                    tr.local.rotation = glm::quat(newRotationEuler);
                                    tr.local.scale = applyScale ? (initialTransform.local.scale * deltaScale) : initialTransform.local.scale;
                                }

                                tr.dirty = true;

                                if (m_Scene->IsRunning())
                                {
                                    Application::SubmitToMainThread([scene = m_Scene, entity, translation = tr.local.translation, rotation = tr.local.rotation]() mutable {
                                        if (entity.IsValid())
                                        {
                                            if (entity.HasComponent<RigidbodyComponent>())
                                            {
                                                auto &rb = entity.GetComponent<RigidbodyComponent>();
                                                rb.isGizmoDragging = true;
                                                if (auto dynActor = rb.dynamicActor.lock())
                                                {
                                                    dynActor->SetPosition(translation, true);
                                                    dynActor->SetRotation(rotation, true);
                                                    dynActor->SetLinearVelocity(glm::vec3(0.0f));
                                                    dynActor->SetAngularVelocity(glm::vec3(0.0f));
                                                }
                                                else if (auto statActor = rb.staticActor.lock())
                                                {
                                                    statActor->SetPosition(translation, true);
                                                    statActor->SetRotation(rotation, true);
                                                }
                                            }
                                            if (entity.HasComponent<Rigidbody2DComponent>())
                                            {
                                                auto &rb2D = entity.GetComponent<Rigidbody2DComponent>();
                                                rb2D.isGizmoDragging = true;
                                                if (scene->GetPhysics2D() && scene->GetPhysics2D()->IsValidBody(rb2D.bodyId))
                                                {
                                                    scene->GetPhysics2D()->SetPosition(rb2D.bodyId, translation);
                                                    scene->GetPhysics2D()->SetRotation(rb2D.bodyId, glm::eulerAngles(rotation).z);
                                                    scene->GetPhysics2D()->SetLinearVelocity(rb2D.bodyId, glm::vec2(0.0f));
                                                    scene->GetPhysics2D()->SetAngularVelocity(rb2D.bodyId, 0.0f);
                                                    scene->GetPhysics2D()->SetAwake(rb2D.bodyId, true);
                                                }
                                            }
                                        }
                                    });
                                }
                            }
                        }

                        // Commit commands when the multi-entity gizmo is released
                        if (!isManipulatingNow && wasManipulating)
                        {
                            if (isPlayOrSimulate)
                            {
                                for (auto &[uuid, entity] : m_SelectedEntities)
                                {
                                    Application::SubmitToMainThread([scene = m_Scene, entity]() mutable {
                                        if (entity.IsValid())
                                        {
                                            if (entity.HasComponent<RigidbodyComponent>())
                                                entity.GetComponent<RigidbodyComponent>().isGizmoDragging = false;
                                            if (entity.HasComponent<Rigidbody2DComponent>())
                                                entity.GetComponent<Rigidbody2DComponent>().isGizmoDragging = false;
                                        }
                                    });
                                }
                            }

                            std::vector<ComponentPropertyBatchCommand<TransformComponent>::Entry> entries;
                            for (auto &[uuid, entity] : m_SelectedEntities)
                            {
                                if (auto it = initialTransforms.find(uuid); it != initialTransforms.end())
                                {
                                    entries.push_back({ uuid, it->second, entity.GetTransform() });
                                }
                            }

                            if (!entries.empty())
                            {
                                CommandManager::AddCommand(CreateScope<ComponentPropertyBatchCommand<TransformComponent>>(m_Scene, std::move(entries)));
                            }
                        }
                    }
                    else if (Entity entity = GetSelectedEntity())
                    {
                        auto &tr = entity.GetTransform();
                        glm::mat4 transformMatrix = tr.world.GetMatrix();
                        const AABB localBounds = ComputeEntityLocalBounds(entity);

                        isManipulatingNow = m_Gizmo.Manipulate(transformMatrix, localBounds);
                        m_Data.isGizmoManipulating = isManipulatingNow;
                        m_Data.isGizmoBeingUse = isManipulatingNow || m_Gizmo.IsHovered();

                        if (isManipulatingNow)
                        {
                            const glm::vec3 preservedLocalScale = tr.local.scale;
                            glm::vec3 translation, rotation, scale;
                            Math::DecomposeTransformEuler(transformMatrix, translation, rotation, scale);
                            const GizmoOperation op = m_Gizmo.GetOperation();
                            const bool applyScale = (op == GizmoOperation::SCALE || op == GizmoOperation::BOUND_SIZING_2D || op == GizmoOperation::BOUND_SIZING_3D);

                            if (entity.GetParentUUID() != UUID(0))
                            {
                                Entity parent = SceneManager::GetEntity(m_Scene, entity.GetParentUUID());
                                const auto &parentTr = parent.GetTransform();
                                const glm::mat4 parentWorld = parentTr.world.GetMatrix();
                                const glm::mat4 localMatrix = glm::inverse(parentWorld) * transformMatrix;

                                glm::vec3 localTranslation, localEuler, localScale;
                                Math::DecomposeTransformEuler(localMatrix, localTranslation, localEuler, localScale);
                                tr.local.translation = localTranslation;
                                tr.local.rotation = glm::quat(localEuler);
                                tr.local.scale = applyScale ? localScale : preservedLocalScale;
                            }
                            else
                            {
                                tr.local.translation = translation;
                                tr.local.rotation = glm::quat(rotation);
                                tr.local.scale = applyScale ? scale : preservedLocalScale;
                            }
                            tr.dirty = true;

                            if (isPlayOrSimulate)
                            {
                                Application::SubmitToMainThread([scene = m_Scene, entity, translation = tr.local.translation, rotation = tr.local.rotation]() mutable {
                                    if (entity.IsValid())
                                    {
                                        if (entity.HasComponent<RigidbodyComponent>())
                                        {
                                            auto &rb = entity.GetComponent<RigidbodyComponent>();
                                            rb.isGizmoDragging = true;
                                            if (auto dynActor = rb.dynamicActor.lock())
                                            {
                                                dynActor->SetPosition(translation, true);
                                                dynActor->SetRotation(rotation, true);
                                                dynActor->SetLinearVelocity(glm::vec3(0.0f));
                                                dynActor->SetAngularVelocity(glm::vec3(0.0f));
                                            }
                                            else if (auto statActor = rb.staticActor.lock())
                                            {
                                                statActor->SetPosition(translation, true);
                                                statActor->SetRotation(rotation, true);
                                            }
                                        }
                                        if (entity.HasComponent<Rigidbody2DComponent>())
                                        {
                                            auto &rb2D = entity.GetComponent<Rigidbody2DComponent>();
                                            rb2D.isGizmoDragging = true;
                                            if (scene->GetPhysics2D() && scene->GetPhysics2D()->IsValidBody(rb2D.bodyId))
                                            {
                                                scene->GetPhysics2D()->SetPosition(rb2D.bodyId, translation);
                                                scene->GetPhysics2D()->SetRotation(rb2D.bodyId, glm::eulerAngles(rotation).z);
                                                scene->GetPhysics2D()->SetLinearVelocity(rb2D.bodyId, glm::vec2(0.0f));
                                                scene->GetPhysics2D()->SetAngularVelocity(rb2D.bodyId, 0.0f);
                                                scene->GetPhysics2D()->SetAwake(rb2D.bodyId, true);
                                            }
                                        }
                                    }
                                });
                            }
                        }

                        // Commit a single command when the gizmo is released (single entity)
                        if (!isManipulatingNow && wasManipulating)
                        {
                            if (isPlayOrSimulate)
                            {
                                Application::SubmitToMainThread([scene = m_Scene, entity]() mutable {
                                    if (entity.IsValid())
                                    {
                                        if (entity.HasComponent<RigidbodyComponent>())
                                            entity.GetComponent<RigidbodyComponent>().isGizmoDragging = false;
                                        if (entity.HasComponent<Rigidbody2DComponent>())
                                            entity.GetComponent<Rigidbody2DComponent>().isGizmoDragging = false;
                                    }
                                });
                            }

                            if (auto it = initialTransforms.find(entity.GetUUID()); it != initialTransforms.end())
                            {
                                CommandManager::AddCommand(CreateScope<ComponentPropertyCommand<TransformComponent>>(m_Scene, entity.GetUUID(), it->second, entity.GetTransform()));
                            }
                        }
                    }
                    else
                    {
                        m_Data.isGizmoManipulating = false;
                        m_Data.isGizmoBeingUse = false;
                    }
                }
            }
            else
            {
                UI::DrawCenteredText("No Scene");
            }
        }

        ImGui::End();
        ImGui::PopStyleVar(2);
    }

    void ScenePanel::RenderSceneGameViewport()
    {
        IGN_PROFILE_FUNCTION();
        if (m_EditorLayer->GetState().gameplayViewportWindow)
        {
            ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
            ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0.0f, 0.0f));
            m_Data.sceneViewportGameplayVisible = ImGui::Begin("Game", &m_EditorLayer->GetState().gameplayViewportWindow,
                ImGuiWindowFlags_NoMouseInputs | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);

            if (m_Data.sceneViewportGameplayVisible)
            {
                // Preview camera (0px edge-to-edge padding)
                if (m_Scene)
                {
                    auto activeSceneRenderer = m_Scene->GetSceneRenderer();

                    // Calculating Scene Viewport location across entire panel
                    const ImVec2 &canvasPos = ImGui::GetCursorScreenPos();
                    const ImVec2 &canvasSize = ImGui::GetContentRegionAvail();

                    if (Entity cameraEntity = m_Scene->GetPrimaryCamera())
                    {
                        auto &cc = cameraEntity.GetComponent<CameraComponent>();
                        ICamera *camera = &cc.camera;

                        ImVec2 baseImagePos = canvasPos;
                        ImVec2 baseImageSize = canvasSize;

                        const float safeCanvasW = glm::max(canvasSize.x, 1.0f);
                        const float safeCanvasH = glm::max(canvasSize.y, 1.0f);
                        const float canvasAspect = safeCanvasW / safeCanvasH;

                        // Calculate the ImGui Image Canvas Aspect Ratio
                        float targetAspect = canvasAspect;
                        if (!cc.camera.IsFreeAspect())
                        {
                            targetAspect = glm::max(cc.camera.GetAspectRatioValue(), 0.0001f);
                        }

                        if (canvasAspect > targetAspect)
                        {
                            baseImageSize.x = safeCanvasH * targetAspect;
                            baseImagePos.x += (safeCanvasW - baseImageSize.x) * 0.5f;
                        }
                        else
                        {
                            baseImageSize.y = safeCanvasW / targetAspect;
                            baseImagePos.y += (safeCanvasH - baseImageSize.y) * 0.5f;
                        }

                        // Calculate the ImGui Image Size by baseImageSize * gamePreviewZoom
                        m_Data.gamePreviewZoom = glm::clamp(m_Data.gamePreviewZoom, 0.25f, 4.0f);
                        ImVec2 imageSize = { baseImageSize.x * m_Data.gamePreviewZoom, baseImageSize.y * m_Data.gamePreviewZoom };

                        // Panning constraint
                        const float maxPanX = glm::max((imageSize.x - baseImageSize.x) * 0.5f, 0.0f);
                        const float maxPanY = glm::max((imageSize.y - baseImageSize.y) * 0.5f, 0.0f);
                        m_Data.gamePreviewPan.x = glm::clamp(m_Data.gamePreviewPan.x, -maxPanX, maxPanX);
                        m_Data.gamePreviewPan.y = glm::clamp(m_Data.gamePreviewPan.y, -maxPanY, maxPanY);

                        // Calculate the ImGui Image Position by the Panning Position
                        ImVec2 imagePos = { baseImagePos.x + (baseImageSize.x - imageSize.x) * 0.5f + m_Data.gamePreviewPan.x, baseImagePos.y + (baseImageSize.y - imageSize.y) * 0.5f + m_Data.gamePreviewPan.y };

                        // ImGui Global Window Cursor Position
                        const ImVec2 cursor = ImGui::GetMousePos();

                        // Check if the Image is containing the Cursor
                        const bool imageHovered = cursor.x >= imagePos.x && cursor.x <= imagePos.x + imageSize.x  // X Bounds
                                               && cursor.y >= imagePos.y && cursor.y <= imagePos.y + imageSize.y; // Y Bounds

                        ImDrawList *drawList = ImGui::GetWindowDrawList();
                        auto target = activeSceneRenderer->GetRenderTarget(camera);

                        if (target)
                        {
                            {

                                // Click inside the gameplay viewport while playing/simulating to re-apply the game
                                // script's requested cursor lock/hide mode (if not scripted, do nothing).
                                const CursorMode requestedMode = InputSystem::GetRequestedCursorMode();
                                const bool scriptWantsMouseControl = (requestedMode == CursorMode::Disabled || requestedMode == CursorMode::Hidden);
                                if (m_Scene->IsRunning() && scriptWantsMouseControl
                                    && (InputSystem::IsCursorForceUnlocked() || !m_SceneFocused) && m_SceneFocusCooldown == 0)
                                {
                                    if (imageHovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left))
                                    {
                                        m_SceneFocused = true;
                                        m_SceneFocusCooldown = 10;
                                        InputSystem::SetCursorForceUnlocked(false);
                                    }
                                }

                                uint32_t localMouseX = 0;
                                uint32_t localMouseY = 0;

                                // We need to store the Game-play Mouse Position if only the Image is hovered
                                if (imageHovered && target->widgetRT)
                                {
                                    const float u = std::clamp((cursor.x - imagePos.x) / std::max(imageSize.x, 1.0f), 0.0f, 1.0f);
                                    const float v = std::clamp((cursor.y - imagePos.y) / std::max(imageSize.y, 1.0f), 0.0f, 1.0f);
                                    localMouseX = static_cast<uint32_t>(u * static_cast<float>(std::max(target->widgetRT->GetWidth(), 1u)));
                                    localMouseY = static_cast<uint32_t>(v * static_cast<float>(std::max(target->widgetRT->GetHeight(), 1u)));

                                    float rx = u * baseImageSize.x;
                                    float ry = v * baseImageSize.y;
                                    InputSystem::SetGameplayMousePosition(rx, ry, true);
                                }
                                else
                                {
                                    // Otherwise set it to Zero and and Disable it
                                    InputSystem::SetGameplayMousePosition(0.0f, 0.0f, false);
                                }

                                // Set the Widget Mouse Position
                                activeSceneRenderer->SetGameplayWidgetMousePosition(localMouseX, localMouseY, imageHovered);
                                activeSceneRenderer->SetCameraWidgetMousePosition(camera, localMouseX, localMouseY, imageHovered);
                            }

                            if (ImGui::IsWindowFocused() && ImGui::IsWindowHovered() && ImGui::IsMouseDragging(ImGuiMouseButton_Middle))
                            {
                                const ImVec2 delta = ImGui::GetIO().MouseDelta;
                                m_Data.gamePreviewPan += glm::vec2(delta.x, delta.y);
                            }

                            globals::GEditor::GameViewport.min = { baseImagePos.x, baseImagePos.y };
                            globals::GEditor::GameViewport.max = { baseImageSize.x, baseImageSize.y };

                            ImTextureID gameplayViewImaage = UI::GetTextureID(target->compositeRT->GetColorAttachment(0));
                            drawList->PushClipRect(baseImagePos, ImVec2(baseImagePos.x + baseImageSize.x, baseImagePos.y + baseImageSize.y), true);
                            drawList->AddImage(gameplayViewImaage, imagePos, ImVec2(imagePos.x + imageSize.x, imagePos.y + imageSize.y));
                            drawList->PopClipRect();
                        }

                        ImGui::SetCursorScreenPos(baseImagePos);
                        ImGui::InvisibleButton("##GamePreviewCanvas", baseImageSize);
                    }
                    else
                    {
                        ImGui::Text("No Camera");
                    }
                }
                else
                {
                    UI::DrawCenteredText("No Scene");
                }
            }
            ImGui::End();
            ImGui::PopStyleVar(2);
        }
    }

    void ScenePanel::RenderToolbar()
    {
        // TOOLBAR:
        constexpr ImVec2 buttonSize = { 28.0f, 28.0f };
        static std::array<const char *, 3> kCameraModeLabels = { "Orbit", "Fly", "2D" };
        int cameraModeIndex = 0;
        switch (m_EditorCamera.GetNavigationMode())
        {
            case EditorCamera::NavigationMode::Fly: cameraModeIndex = 1; break;
            case EditorCamera::NavigationMode::Mode2D: cameraModeIndex = 2; break;
            default: cameraModeIndex = 0; break;
        }

        ImGui::BeginDisabled(m_Scene == nullptr);

        ImGui::SetNextItemWidth(96.0f);
        if (ImGui::Combo("##camera_mode", &cameraModeIndex, kCameraModeLabels.data(), static_cast<int>(kCameraModeLabels.size())))
        {
            const auto mode = cameraModeIndex == 0 ? EditorCamera::NavigationMode::Orbit :
                (cameraModeIndex == 1 ? EditorCamera::NavigationMode::Fly : EditorCamera::NavigationMode::Mode2D);
            const auto previousMode = m_EditorCamera.GetNavigationMode();

            if (previousMode == EditorCamera::NavigationMode::Mode2D)
            {
                m_EditorCamera2D = m_EditorCamera;
            }
            else
            {
                m_EditorCamera3D = m_EditorCamera;
            }

            if (mode == EditorCamera::NavigationMode::Mode2D)
            {
                if (m_EditorCamera2D)
                {
                    m_EditorCamera = *m_EditorCamera2D;
                }
            }
            else
            {
                if (m_EditorCamera3D)
                {
                    m_EditorCamera = *m_EditorCamera3D;
                }
            }

            m_EditorCamera.UpdateView();
            m_EditorCamera.SetNavigationMode(mode);
        }

        ImGui::SameLine();
        if (m_EditorCamera.GetNavigationMode() == EditorCamera::NavigationMode::Mode2D)
        {
            ImGui::TextUnformatted("Pan Snap");
            ImGui::SameLine();
            ImGui::SetNextItemWidth(80.0f);
            ImGui::DragFloat("##CameraPanSnap", &m_ViewportData.panSnapValue, 0.05f, 0.0f, 100.0f);
            m_EditorCamera.SetPanSnapValue(m_ViewportData.panSnapValue);
        }
        else
        {
            m_EditorCamera.SetPanSnapValue(0.0f);
            static constexpr std::array<const char *, 8> kViewPresetLabels = {
                "Perspective", "2.5D Ortho", "Top", "Bottom", "Front", "Back", "Left", "Right"
            };
            int viewPresetIndex = static_cast<int>(m_EditorCamera.GetViewPreset());
            if (viewPresetIndex < 0 || viewPresetIndex >= static_cast<int>(kViewPresetLabels.size()))
            {
                viewPresetIndex = 0;
            }
            ImGui::SetNextItemWidth(112.0f);
            if (ImGui::Combo("##view_preset", &viewPresetIndex, kViewPresetLabels.data(), static_cast<int>(kViewPresetLabels.size())))
            {
                m_EditorCamera.SetViewPreset(static_cast<EditorCamera::EditorViewPreset>(viewPresetIndex));
                m_EditorCamera3D = m_EditorCamera;
            }
        }

        ImGui::SameLine();
        if (UI::IconButton("##editor_camera_settings", ICON_LC_SLIDERS_HORIZONTAL, UI::ButtonVariant::Ghost, UI::ButtonSize::IconMd, "Editor Camera Settings"))
        {
            ImGui::OpenPopup("##EditorCameraSettingsPopup");
        }

        if (ImGui::BeginPopup("##EditorCameraSettingsPopup"))
        {
            ImGui::TextUnformatted("Editor Camera Settings");
            ImGui::Separator();

            bool changed = false;
            bool projectionChanged = false;

            ImGui::PushItemWidth(140.0f);

            float flySpeed = m_EditorCamera.GetFlySpeed();
            if (ImGui::DragFloat("Fly Speed", &flySpeed, 0.25f, 0.1f, 500.0f, "%.2f"))
            {
                m_EditorCamera.SetFlySpeed(flySpeed);
                changed = true;
            }

            if (ImGui::DragFloat("Mouse Sensitivity", &m_EditorCamera.controls.mouseSensitivity, 0.0001f, 0.0002f, 0.05f, "%.4f"))
                changed = true;

            if (ImGui::DragFloat("Pan Sensitivity", &m_EditorCamera.controls.panSensitivity, 0.0001f, 0.0001f, 0.05f, "%.4f"))
                changed = true;

            if (ImGui::DragFloat("Zoom Sensitivity", &m_EditorCamera.controls.zoomSensitivity, 0.05f, 0.1f, 20.0f, "%.2f"))
                changed = true;

            ImGui::Separator();

            if (ImGui::Checkbox("Enable Inertia", &m_EditorCamera.controls.enableInertia))
                changed = true;

            if (ImGui::SliderFloat("Inertia Damping", &m_EditorCamera.controls.inertiaDamping, 0.0f, 0.99f, "%.2f"))
                changed = true;

            if (ImGui::SliderFloat("Zoom Damping", &m_EditorCamera.controls.zoomDamping, 0.0f, 0.99f, "%.2f"))
                changed = true;

            float focusSpeed = m_EditorCamera.GetFocusSpeed();
            if (ImGui::DragFloat("Focus Speed", &focusSpeed, 0.25f, 1.0f, 50.0f, "%.1f"))
            {
                m_EditorCamera.SetFocusSpeed(focusSpeed);
                changed = true;
            }

            ImGui::Separator();

            if (ImGui::SliderFloat("FOV", &m_EditorCamera.fov, 15.0f, 120.0f, "%.1f"))
            {
                changed = true;
                projectionChanged = true;
            }

            if (ImGui::DragFloat("Near Plane", &m_EditorCamera.nearPlane, 0.01f, 0.005f, 10.0f, "%.3f"))
            {
                m_EditorCamera.nearPlane = std::max(0.001f, m_EditorCamera.nearPlane);
                changed = true;
                projectionChanged = true;
            }

            if (ImGui::DragFloat("Far Plane", &m_EditorCamera.farPlane, 5.0f, 10.0f, 10000.0f, "%.1f"))
            {
                m_EditorCamera.farPlane = std::max(m_EditorCamera.nearPlane + 1.0f, m_EditorCamera.farPlane);
                changed = true;
                projectionChanged = true;
            }

            ImGui::PopItemWidth();
            ImGui::Separator();

            if (UI::Button("Reset Defaults", UI::ButtonVariant::Outline, UI::ButtonSize::Small))
            {
                m_EditorCamera.ResetControlSettings();
                changed = true;
                projectionChanged = true;
            }

            if (projectionChanged)
            {
                const glm::uvec2 vp = m_EditorCamera.GetViewportSize();
                if (vp.x > 0 && vp.y > 0)
                {
                    m_EditorCamera.UpdateProjection(vp.x, vp.y);
                }
            }

            if (changed)
            {
                auto syncSettings = [this](std::optional<EditorCamera> &cachedCam)
                {
                    if (!cachedCam.has_value())
                        return;
                    cachedCam->controls = m_EditorCamera.controls;
                    cachedCam->SetFlySpeed(m_EditorCamera.GetFlySpeed());
                    cachedCam->SetFocusSpeed(m_EditorCamera.GetFocusSpeed());
                    cachedCam->fov = m_EditorCamera.fov;
                    cachedCam->nearPlane = m_EditorCamera.nearPlane;
                    cachedCam->farPlane = m_EditorCamera.farPlane;
                    const glm::uvec2 vp = cachedCam->GetViewportSize();
                    if (vp.x > 0 && vp.y > 0)
                    {
                        cachedCam->UpdateProjection(vp.x, vp.y);
                    }
                };
                syncSettings(m_EditorCamera2D);
                syncSettings(m_EditorCamera3D);
            }

            ImGui::EndPopup();
        }

        ImGui::SameLine();

        // Editing Mode Dropdown (Selection / Landscape)
        {
            static const char *modeNames[] = { "Selection", "Landscape" };
            int modeIdx = static_cast<int>(m_Data.viewportMode);
            ImGui::SetNextItemWidth(108.0f);
            if (ImGui::Combo("##EditorViewportMode", &modeIdx, modeNames, IM_ARRAYSIZE(modeNames)))
            {
                SetViewportMode(static_cast<EditorViewportMode>(modeIdx));
            }
            if (ImGui::IsItemHovered())
            {
                ImGui::SetTooltip("Switch between Entity Selection & Landscape Editing");
            }
        }

        ImGui::SameLine();

        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(2, 0));
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(2, 2));

        if (m_Data.viewportMode == EditorViewportMode::Selection)
        {
            if (UI::IconButton("Picking", ICON_LC_MOUSE_POINTER_2, UI::ButtonVariant::Ghost, UI::ButtonSize::IconMd, "Pick Entity", m_Data.gizmoOp == GizmoOperation::NONE))
                SetGizmoOperation(GizmoOperation::NONE);

            ImGui::SameLine();
            if (UI::IconButton("Translate", ICON_LC_MOVE_3D, UI::ButtonVariant::Ghost, UI::ButtonSize::IconMd, "Translate Entity", m_Data.gizmoOp == GizmoOperation::TRANSLATE))
                SetGizmoOperation(GizmoOperation::TRANSLATE);

            ImGui::SameLine();
            if (UI::IconButton("Rotate", ICON_LC_ROTATE_3D, UI::ButtonVariant::Ghost, UI::ButtonSize::IconMd, "Rotate Entity", m_Data.gizmoOp == GizmoOperation::ROTATE))
                SetGizmoOperation(GizmoOperation::ROTATE);

            ImGui::SameLine();
            if (UI::IconButton("Scale", ICON_LC_SCALE_3D, UI::ButtonVariant::Ghost, UI::ButtonSize::IconMd, "Scale Entity", m_Data.gizmoOp == GizmoOperation::SCALE))
                SetGizmoOperation(GizmoOperation::SCALE);

            {
                ImGui::SameLine();
                if (UI::IconButton("2D Bounds", ICON_LC_SQUARE, UI::ButtonVariant::Ghost, UI::ButtonSize::IconMd, "2D Bounds", m_Data.gizmoOp == GizmoOperation::BOUND_SIZING_2D))
                    SetGizmoOperation(GizmoOperation::BOUND_SIZING_2D);
            }

            if (m_EditorCamera.GetNavigationMode() != EditorCamera::NavigationMode::Mode2D)
            {
                ImGui::SameLine();
                if (UI::IconButton("3D Bounds", ICON_LC_CUBOID, UI::ButtonVariant::Ghost, UI::ButtonSize::IconMd, "3D Bounds", m_Data.gizmoOp == GizmoOperation::BOUND_SIZING_3D))
                    SetGizmoOperation(GizmoOperation::BOUND_SIZING_3D);
            }

            ImGui::SameLine();
            ImGui::Spacing();
            ImGui::SameLine();

            const bool isLocal = m_Gizmo.GetMode() == GizmoMode::LOCAL;
            if (UI::Button(isLocal ? "Local" : "World", isLocal ? UI::ButtonVariant::Ghost : UI::ButtonVariant::Primary, UI::ButtonSize::IconMd, ImVec2(0.0f, 0.0f), isLocal ? ICON_LC_MOVE_3D : ICON_LC_GLOBE))
                SetGizmoMode(isLocal ? GizmoMode::WORLD : GizmoMode::LOCAL);

            ImGui::PopStyleVar(2);

            ImGui::SameLine();
            ImGui::SetNextItemWidth(90.0f);
            switch (m_Gizmo.GetOperation())
            {
            default:
            case GizmoOperation::TRANSLATE:
                ImGui::DragFloat("##GizmoSnapping", &m_ViewportData.snapValues[0], 0.05f, 0.0f, 100.0f, "Snap %.2f");
                break;
            case GizmoOperation::ROTATE:
                ImGui::DragFloat("##GizmoSnapping", &m_ViewportData.snapValues[1], 0.05f, 0.0f, 100.0f, "Snap %.2f");
                break;
            case GizmoOperation::SCALE:
            case GizmoOperation::BOUND_SIZING_2D:
            case GizmoOperation::BOUND_SIZING_3D:
                ImGui::DragFloat("##GizmoSnapping", &m_ViewportData.snapValues[2], 0.05f, 0.0f, 100.0f, "Snap %.2f");
                break;
            }
        }
        else // EditorViewportMode::Landscape
        {
            if (UI::IconButton("Sculpt", ICON_LC_MOUNTAIN, UI::ButtonVariant::Ghost, UI::ButtonSize::IconMd, "Sculpt Terrain", m_TerrainEditor.toolMode == TerrainToolMode::Sculpt))
                m_TerrainEditor.SetToolMode(TerrainToolMode::Sculpt);

            ImGui::SameLine();
            if (UI::IconButton("Paint", ICON_LC_PAINTBRUSH, UI::ButtonVariant::Ghost, UI::ButtonSize::IconMd, "Paint Terrain Layers", m_TerrainEditor.toolMode == TerrainToolMode::Paint))
                m_TerrainEditor.SetToolMode(TerrainToolMode::Paint);

            ImGui::SameLine();
            if (UI::IconButton("Foliage", ICON_LC_TREES, UI::ButtonVariant::Ghost, UI::ButtonSize::IconMd, "Paint Foliage", m_TerrainEditor.toolMode == TerrainToolMode::Foliage))
                m_TerrainEditor.SetToolMode(TerrainToolMode::Foliage);

            ImGui::PopStyleVar(2);

            ImGui::SameLine();
            if (m_TerrainEditor.toolMode == TerrainToolMode::Sculpt)
            {
                static const char *sculptModes[] = { "Raise", "Lower", "Flatten", "Smooth", "Noise" };
                int mIdx = 0;
                switch (m_TerrainEditor.brush.mode)
                {
                    case BrushMode::Raise: mIdx = 0; break;
                    case BrushMode::Lower: mIdx = 1; break;
                    case BrushMode::Flatten: mIdx = 2; break;
                    case BrushMode::Smooth: mIdx = 3; break;
                    case BrushMode::Noise: mIdx = 4; break;
                    default: mIdx = 0; break;
                }
                ImGui::SetNextItemWidth(85.0f);
                if (ImGui::Combo("##LandscapeSculptMode", &mIdx, sculptModes, IM_ARRAYSIZE(sculptModes)))
                {
                    static const BrushMode map[] = { BrushMode::Raise, BrushMode::Lower, BrushMode::Flatten, BrushMode::Smooth, BrushMode::Noise };
                    m_TerrainEditor.brush.mode = map[mIdx];
                }
            }
            else
            {
                static const char *paintModes[] = { "Paint", "Erase" };
                int pIdx = (m_TerrainEditor.brush.mode == BrushMode::Erase) ? 1 : 0;
                ImGui::SetNextItemWidth(76.0f);
                if (ImGui::Combo("##LandscapePaintMode", &pIdx, paintModes, IM_ARRAYSIZE(paintModes)))
                {
                    m_TerrainEditor.brush.mode = (pIdx == 1) ? BrushMode::Erase : BrushMode::Paint;
                }
            }

            ImGui::SameLine();
            ImGui::SetNextItemWidth(78.0f);
            ImGui::DragFloat("##LandscapeRadius", &m_TerrainEditor.brush.radius, 0.5f, 0.5f, 500.0f, "R %.1f");

            ImGui::SameLine();
            ImGui::SetNextItemWidth(78.0f);
            ImGui::DragFloat("##LandscapeStrength", &m_TerrainEditor.brush.strength, 0.1f, 0.05f, 100.0f, "S %.1f");

            ImGui::SameLine();
            ImGui::SetNextItemWidth(72.0f);
            ImGui::DragFloat("##LandscapeFalloff", &m_TerrainEditor.brush.fallOff, 0.02f, 0.0f, 1.0f, "F %.2f");

            if (!GetSelectedEntity().IsValid() || !GetSelectedEntity().HasComponent<TerrainComponent>())
            {
                ImGui::SameLine();
                if (UI::Button("Create Terrain", UI::ButtonVariant::Primary, UI::ButtonSize::Small, ImVec2(0.0f, 0.0f), ICON_LC_PLUS))
                {
                    Entity tEnt = SceneManager::CreateEmptyEntity(m_Scene, "Terrain");
                    if (tEnt.IsValid())
                    {
                        auto &tc = tEnt.AddComponent<TerrainComponent>();
                        tc.data = CreateRef<TerrainData>();
                        tc.data->InitFlat(tc.resolution, tc.worldSize, tc.maxHeight);
                        SetSelectedEntity(tEnt);
                    }
                }
            }
        }
        ImGui::SameLine();

        const bool isScenePlaying = m_Scene && m_Scene->IsPlaying();
        const bool isSceneReadyToPlay = m_Scene && m_Scene->IsReadyToPlay();
        const bool canClickPlay = m_Scene && (isScenePlaying || isSceneReadyToPlay);

        ImGui::SameLine();
        ImGui::BeginDisabled(!canClickPlay);
        if (UI::IconButton("##play_button", isScenePlaying ? ICON_LC_SQUARE : ICON_LC_PLAY, UI::ButtonVariant::Ghost, UI::ButtonSize::IconMd, "Play Scene", isSceneReadyToPlay))
        {
            if (isScenePlaying)
            {
                Application::SubmitToMainThread([this]()
                {
                    m_EditorLayer->OnSceneStop();
                    m_SceneFocused = false;
                });
#if _WIN32
                HWND hwnd = Application::GetInstance()->GetWindow()->GetNativeWindow();
                COLORREF rgbRed = 0x00E86071;
                DwmSetWindowAttribute(hwnd, DWMWA_BORDER_COLOR, &rgbRed, sizeof(rgbRed));
#endif
            }
            else
            {
                Application::SubmitToMainThread([this]()
                {
                    m_EditorLayer->OnScenePlay();
                    m_SceneFocused = true;
                });
#if _WIN32
                HWND hwnd = Application::GetInstance()->GetWindow()->GetNativeWindow();
                COLORREF rgbRed = 0x000000AB;
                DwmSetWindowAttribute(hwnd, DWMWA_BORDER_COLOR, &rgbRed, sizeof(rgbRed));
#endif
            }
        }
        ImGui::EndDisabled();
        if (!canClickPlay && m_Scene && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
        {
            const SceneAssetLoadProgress progress = m_Scene->GetAssetLoadProgress();
            ImGui::SetTooltip("Waiting for scene assets to load (%zu/%zu)...", progress.readyAssets, progress.totalAssets);
        }

        const bool isSceneSimulate = m_Scene && m_Scene->IsSimulating();
        const bool canClickSimulate = m_Scene && (isSceneSimulate || isSceneReadyToPlay);

        ImGui::SameLine();
        ImGui::BeginDisabled(!canClickSimulate);
        if (UI::IconButton("##simulate_button", isSceneSimulate ? ICON_LC_SQUARE : ICON_LC_COG, UI::ButtonVariant::Ghost, UI::ButtonSize::IconMd, "Simulate Scene", isSceneReadyToPlay))
        {
            if (isSceneSimulate)
            {
                Application::SubmitToMainThread([this]()
                {
                    m_EditorLayer->OnSceneStop();
                    m_SceneFocused = false;
                });
#if _WIN32
                HWND hwnd = Application::GetInstance()->GetWindow()->GetNativeWindow();
                COLORREF rgbRed = 0x00E86071;
                DwmSetWindowAttribute(hwnd, DWMWA_BORDER_COLOR, &rgbRed, sizeof(rgbRed));
#endif
            }
            else
            {
                Application::SubmitToMainThread([this]()
                    {
                        m_EditorLayer->OnSceneSimulate();
                        m_SceneFocused = true;
                    });
#if _WIN32
                HWND hwnd = Application::GetInstance()->GetWindow()->GetNativeWindow();
                COLORREF rgbRed = 0x000000AB;
                DwmSetWindowAttribute(hwnd, DWMWA_BORDER_COLOR, &rgbRed, sizeof(rgbRed));
#endif
            }
        }
        ImGui::EndDisabled();
        if (!canClickSimulate && m_Scene && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
        {
            const SceneAssetLoadProgress progress = m_Scene->GetAssetLoadProgress();
            ImGui::SetTooltip("Waiting for scene assets to load (%zu/%zu)...", progress.readyAssets, progress.totalAssets);
        }

        ImGui::SameLine();
        ImGui::Spacing();
        ImGui::SameLine();
        if (UI::Button("Scalability", UI::ButtonVariant::Outline, UI::ButtonSize::IconMd, ImVec2(0.0f, 0.0f), ICON_LC_SLIDERS_HORIZONTAL))
        {
            ImGui::OpenPopup("##ScalabilityPopup");
        }

        if (ImGui::BeginPopup("##ScalabilityPopup"))
        {
            if (auto sr = m_EditorLayer ? m_EditorLayer->GetSceneRenderer() : nullptr)
            {
                auto &rs = sr->sceneRenderSettings;
                auto &sc = rs.scalability;
                bool changed = false;

                static constexpr const char *kLevelLabels[] = { "LOW", "MEDIUM", "HIGH", "ULTRA" };
                auto drawLevelRow = [&](const char *label, ScalabilityLevel &level, bool isOverall)
                {
                    ImGui::PushID(label);
                    ImGui::AlignTextToFramePadding();
                    ImGui::TextUnformatted(label);
                    ImGui::SameLine(155.0f);
                    for (int i = 0; i < 4; ++i)
                    {
                        if (i > 0) ImGui::SameLine(0.0f, 4.0f);
                        const bool active = (static_cast<int>(level) == i);
                        if (UI::Button(kLevelLabels[i], active ? UI::ButtonVariant::Primary : UI::ButtonVariant::Outline, UI::ButtonSize::Small))
                        {
                            const auto newLevel = static_cast<ScalabilityLevel>(i);
                            if (isOverall)
                            {
                                rs.ApplyOverallScalability(newLevel);
                            }
                            else
                            {
                                level = newLevel;
                                rs.ApplyIndividualScalability();
                            }
                            changed = true;
                        }
                    }
                    ImGui::PopID();
                };

                drawLevelRow("Overall Scalability", sc.overall, true);
                ImGui::Separator();
                drawLevelRow("Shadows", sc.shadows, false);
                drawLevelRow("Global Illumination", sc.globalIllumination, false);
                {
                    ImGui::PushID("Ambient Occlusion");
                    ImGui::AlignTextToFramePadding();
                    ImGui::TextUnformatted("Ambient Occlusion");
                    ImGui::SameLine(155.0f);
                    struct AOOption { const char *label; AOMode mode; };
                    static constexpr AOOption kAOOptions[] = {
                        { "NONE", AOMode::Off  },
                        { "SSAO", AOMode::SSAO },
                        { "GTAO", AOMode::GTAO },
                    };
                    for (int i = 0; i < 3; ++i)
                    {
                        if (i > 0) ImGui::SameLine(0.0f, 4.0f);
                        const bool active = (sc.ambientOcclusion == kAOOptions[i].mode);
                        if (UI::Button(kAOOptions[i].label, active ? UI::ButtonVariant::Primary : UI::ButtonVariant::Outline, UI::ButtonSize::Small))
                        {
                            sc.ambientOcclusion = kAOOptions[i].mode;
                            rs.ApplyIndividualScalability();
                            changed = true;
                        }
                    }
                    ImGui::PopID();
                }
                drawLevelRow("Reflections", sc.reflections, false);
                drawLevelRow("Resolution Scale", sc.resolutionScale, false);
                drawLevelRow("Post Processing", sc.postProcessing, false);

                ImGui::Separator();
                ImGui::AlignTextToFramePadding();
                ImGui::TextUnformatted("Anti-Aliasing");
                ImGui::SameLine(155.0f);
                {
                    struct AAOption { const char *label; SampleMethod method; };
                    static constexpr AAOption kAAOptions[] = {
                        { "NONE", SampleMethod::NONE },
                        { "MSAA", SampleMethod::MSAA },
                        { "FXAA", SampleMethod::FXAA },
                        { "TAA",  SampleMethod::TAA  },
                    };
                    for (int i = 0; i < 4; ++i)
                    {
                        if (i > 0) ImGui::SameLine(0.0f, 4.0f);
                        const bool active = (rs.sampleMethod == kAAOptions[i].method);
                        if (UI::Button(kAAOptions[i].label, active ? UI::ButtonVariant::Primary : UI::ButtonVariant::Outline, UI::ButtonSize::Small))
                        {
                            sr->SetSampleMethod(kAAOptions[i].method);
                            changed = true;
                        }
                    }
                }

                if (rs.sampleMethod == SampleMethod::MSAA)
                {
                    ImGui::AlignTextToFramePadding();
                    ImGui::TextUnformatted("MSAA Samples");
                    ImGui::SameLine(155.0f);
                    static constexpr int kMSAASamples[] = { 2, 4, 8 };
                    static constexpr const char *kMSAALabels[] = { "2x", "4x", "8x" };
                    for (int i = 0; i < 3; ++i)
                    {
                        if (i > 0) ImGui::SameLine(0.0f, 4.0f);
                        const bool active = (rs.msaaProperties.sampleCount == kMSAASamples[i]);
                        if (UI::Button(kMSAALabels[i], active ? UI::ButtonVariant::Primary : UI::ButtonVariant::Outline, UI::ButtonSize::Small))
                        {
                            rs.msaaProperties.sampleCount = kMSAASamples[i];
                            changed = true;
                        }
                    }
                }
                else if (rs.sampleMethod == SampleMethod::FXAA)
                {
                    ImGui::SetNextItemWidth(220.0f);
                    if (ImGui::SliderFloat("Subpixel Quality", &rs.fxaaProperties.subpixQuality, 0.0f, 1.0f, "%.2f"))
                        changed = true;
                    ImGui::SetNextItemWidth(220.0f);
                    if (ImGui::SliderFloat("Edge Threshold", &rs.fxaaProperties.edgeThreshold, 0.063f, 0.333f, "%.3f"))
                        changed = true;
                    ImGui::SetNextItemWidth(220.0f);
                    if (ImGui::SliderFloat("Min Threshold", &rs.fxaaProperties.edgeThresholdMin, 0.015f, 0.0833f, "%.4f"))
                        changed = true;
                }
                else if (rs.sampleMethod == SampleMethod::TAA)
                {
                    ImGui::SetNextItemWidth(220.0f);
                    if (ImGui::SliderFloat("TAA Blend Factor", &rs.taaProperties.blendFactor, 0.02f, 1.0f, "%.2f"))
                        changed = true;
                }

                if (changed)
                {
                    rs.SyncToScene(m_Scene, &GetViewportCamera());
                    m_EditorLayer->m_State.editorRequestToResize = true;
                    m_EditorLayer->m_State.gameplayRequestToResize = true;
                    if (auto proj = m_EditorLayer->GetActiveProject())
                    {
                        rs.SerializeToFile(proj->GetDirectory() / "GameSettings.ign");
                    }
                }
            }
            ImGui::EndPopup();
        }

        ImGui::EndDisabled();
    }

    AABB ScenePanel::ComputeEntityLocalBounds(Entity entity) const
    {
        if (!entity.IsValid())
        {
            return AABB(glm::vec3(0.0f), glm::vec3(1.0f));
        }

        AssetManager *am = AssetManager::GetInstance();
        if (entity.HasComponent<StaticMeshComponent>() && am)
        {
            const auto &smc = entity.GetComponent<StaticMeshComponent>();
            if (smc.handle != AssetHandle(0))
            {
                if (Ref<StaticMesh> mesh = am->GetAsset<StaticMesh>(smc.handle))
                {
                    const AABB &aabb = (glm::length(mesh->localAABB.GetSize()) > 1e-4f)
                        ? mesh->localAABB
                        : mesh->CalculateLocalAABB();
                    if (glm::length(aabb.GetSize()) > 1e-4f)
                    {
                        return aabb;
                    }
                }
            }
        }

        if (entity.HasComponent<SkeletalMeshComponent>() && am)
        {
            const auto &skc = entity.GetComponent<SkeletalMeshComponent>();
            if (skc.handle != AssetHandle(0))
            {
                if (Ref<SkeletalMesh> mesh = am->GetAsset<SkeletalMesh>(skc.handle))
                {
                    const AABB &aabb = (glm::length(mesh->localAABB.GetSize()) > 1e-4f)
                        ? mesh->localAABB
                        : mesh->CalculateLocalAABB();
                    if (glm::length(aabb.GetSize()) > 1e-4f)
                    {
                        return aabb;
                    }
                }
            }
        }

        if (entity.HasComponent<Sprite2DComponent>() || entity.HasComponent<Circle2DComponent>() || entity.HasComponent<TextComponent>())
        {
            return AABB::FromMinMax(glm::vec3(-0.5f, -0.5f, 0.0f), glm::vec3(0.5f, 0.5f, 0.0f));
        }

        return AABB(glm::vec3(0.0f), glm::vec3(1.0f));
    }

    void ScenePanel::SetViewportMode(EditorViewportMode mode)
    {
        m_Data.viewportMode = mode;
        if (mode == EditorViewportMode::Landscape)
        {
            Entity sel = GetSelectedEntity();
            if ((!sel.IsValid() || !sel.HasComponent<TerrainComponent>()) && m_Scene && m_Scene->registry)
            {
                auto view = m_Scene->registry->view<TerrainComponent>();
                for (entt::entity e : view)
                {
                    SetSelectedEntity(Entity{ e, m_Scene });
                    break;
                }
            }
            if (m_TerrainEditor.toolMode == TerrainToolMode::None)
            {
                m_TerrainEditor.SetToolMode(TerrainToolMode::Sculpt);
            }
            SetGizmoOperation(GizmoOperation::NONE);
        }
        else
        {
            Entity sel = GetSelectedEntity();
            if (m_TerrainEditor.IsStroking() && sel.IsValid() && sel.HasComponent<TerrainComponent>())
            {
                m_TerrainEditor.EndStroke(m_Scene, sel.GetUUID(), sel.GetComponent<TerrainComponent>());
            }
            m_TerrainEditor.SetToolMode(TerrainToolMode::None);
        }
    }

    void ScenePanel::SubmitGizmoForRender(SceneRenderer *renderer, ICamera *camera)
    {
        if (!renderer)
        {
            return;
        }

        if (m_Scene && !m_Scene->IsPlaying() && m_Data.viewportMode == EditorViewportMode::Landscape && m_TerrainEditor.IsActive() && camera)
        {
            Entity sel = GetSelectedEntity();
            if (sel.IsValid() && sel.HasComponent<TerrainComponent>() && m_TerrainEditor.hasHoverHit)
            {
                const auto &tc = sel.GetComponent<TerrainComponent>();
                if (tc.data)
                {
                    const glm::mat4 worldMat = sel.GetComponent<TransformComponent>().world.GetMatrix();
                    const glm::mat4 invWorld = glm::inverse(worldMat);
                    const glm::vec3 localHit = glm::vec3(invWorld * glm::vec4(m_TerrainEditor.hoverWorldPos, 1.0f));

                    const bool invert = (ImGui::GetCurrentContext() != nullptr) && (ImGui::GetIO().KeyShift);
                    const bool isLower = (m_TerrainEditor.toolMode == TerrainToolMode::Sculpt)
                        && ((m_TerrainEditor.brush.mode == BrushMode::Lower && !invert) || (m_TerrainEditor.brush.mode == BrushMode::Raise && invert));
                    const bool isErase = (m_TerrainEditor.toolMode != TerrainToolMode::Sculpt)
                        && ((m_TerrainEditor.brush.mode == BrushMode::Erase && !invert) || (m_TerrainEditor.brush.mode == BrushMode::Paint && invert));

                    glm::vec4 primaryColor(0.15f, 0.88f, 1.0f, 1.0f);
                    if (isLower || isErase)
                        primaryColor = glm::vec4(1.0f, 0.35f, 0.25f, 1.0f);
                    else if (m_TerrainEditor.toolMode == TerrainToolMode::Sculpt && m_TerrainEditor.brush.mode == BrushMode::Flatten)
                        primaryColor = glm::vec4(1.0f, 0.72f, 0.18f, 1.0f);
                    else if (m_TerrainEditor.toolMode == TerrainToolMode::Sculpt && m_TerrainEditor.brush.mode == BrushMode::Smooth)
                        primaryColor = glm::vec4(0.72f, 0.45f, 1.0f, 1.0f);
                    else if (m_TerrainEditor.toolMode == TerrainToolMode::Paint)
                        primaryColor = glm::vec4(1.0f, 0.80f, 0.20f, 1.0f);
                    else if (m_TerrainEditor.toolMode == TerrainToolMode::Foliage)
                        primaryColor = glm::vec4(0.28f, 0.95f, 0.40f, 1.0f);

                    GizmoDrawList terrainGizmo;
                    const float camDist = std::max(1.0f, glm::length(camera->position - m_TerrainEditor.hoverWorldPos));
                    const float ribbonHalfWidth = std::clamp(camDist * 0.0045f, 0.06f, 0.65f);

                    auto appendTerrainRing = [&](float r, float halfW, const glm::vec4 &col, bool translucent)
                    {
                        if (r <= 0.05f) return;
                        constexpr int kSegs = 64;
                        const float innerR = std::max(0.02f, r - halfW);
                        const float outerR = r + halfW;
                        auto &dst = translucent ? terrainGizmo.dynamicTranslucentTriangles : terrainGizmo.dynamicOpaqueTriangles;

                        for (int s = 0; s < kSegs; ++s)
                        {
                            const float a0 = (static_cast<float>(s) / static_cast<float>(kSegs)) * glm::two_pi<float>();
                            const float a1 = (static_cast<float>(s + 1) / static_cast<float>(kSegs)) * glm::two_pi<float>();
                            const float c0 = std::cos(a0), s0 = std::sin(a0);
                            const float c1 = std::cos(a1), s1 = std::sin(a1);

                            auto sampleWorld = [&](float rad, float ca, float sa) -> glm::vec3
                            {
                                const float lx = localHit.x + ca * rad;
                                const float lz = localHit.z + sa * rad;
                                const float ly = tc.data->SampleHeight(lx, lz) + 0.08f;
                                return glm::vec3(worldMat * glm::vec4(lx, ly, lz, 1.0f));
                            };

                            const glm::vec3 pIn0 = sampleWorld(innerR, c0, s0);
                            const glm::vec3 pOut0 = sampleWorld(outerR, c0, s0);
                            const glm::vec3 pIn1 = sampleWorld(innerR, c1, s1);
                            const glm::vec3 pOut1 = sampleWorld(outerR, c1, s1);

                            GizmoVertex v;
                            v.normal = m_TerrainEditor.hoverWorldNormal;
                            v.color = col;
                            v.hoverFactor = m_TerrainEditor.IsStroking() ? 1.0f : 0.25f;
                            v.shadingMode = 1u;

                            v.position = pIn0;  dst.push_back(v);
                            v.position = pOut0; dst.push_back(v);
                            v.position = pOut1; dst.push_back(v);

                            v.position = pIn0;  dst.push_back(v);
                            v.position = pOut1; dst.push_back(v);
                            v.position = pIn1;  dst.push_back(v);
                        }
                    };

                    // Outer brush ring + inner falloff ring
                    appendTerrainRing(m_TerrainEditor.brush.radius, ribbonHalfWidth, primaryColor, false);
                    const float innerR = m_TerrainEditor.brush.radius * std::clamp(1.0f - m_TerrainEditor.brush.fallOff, 0.0f, 1.0f);
                    if (innerR > 0.15f && innerR < m_TerrainEditor.brush.radius * 0.96f)
                    {
                        appendTerrainRing(innerR, ribbonHalfWidth * 0.7f, glm::vec4(primaryColor.r, primaryColor.g, primaryColor.b, 0.55f), true);
                    }

                    // Translucent soft disc inside brush area
                    {
                        constexpr int kDiscSegs = 40;
                        const glm::vec4 discCol(primaryColor.r, primaryColor.g, primaryColor.b, m_TerrainEditor.IsStroking() ? 0.20f : 0.11f);
                        const glm::vec3 centerPt = m_TerrainEditor.hoverWorldPos + m_TerrainEditor.hoverWorldNormal * 0.06f;
                        for (int s = 0; s < kDiscSegs; ++s)
                        {
                            const float a0 = (static_cast<float>(s) / static_cast<float>(kDiscSegs)) * glm::two_pi<float>();
                            const float a1 = (static_cast<float>(s + 1) / static_cast<float>(kDiscSegs)) * glm::two_pi<float>();
                            const float lx0 = localHit.x + std::cos(a0) * m_TerrainEditor.brush.radius;
                            const float lz0 = localHit.z + std::sin(a0) * m_TerrainEditor.brush.radius;
                            const float lx1 = localHit.x + std::cos(a1) * m_TerrainEditor.brush.radius;
                            const float lz1 = localHit.z + std::sin(a1) * m_TerrainEditor.brush.radius;
                            const glm::vec3 p0 = glm::vec3(worldMat * glm::vec4(lx0, tc.data->SampleHeight(lx0, lz0) + 0.06f, lz0, 1.0f));
                            const glm::vec3 p1 = glm::vec3(worldMat * glm::vec4(lx1, tc.data->SampleHeight(lx1, lz1) + 0.06f, lz1, 1.0f));

                            GizmoVertex v;
                            v.normal = m_TerrainEditor.hoverWorldNormal;
                            v.color = discCol;
                            v.shadingMode = 1u;
                            v.position = centerPt; terrainGizmo.dynamicTranslucentTriangles.push_back(v);
                            v.position = p0;       terrainGizmo.dynamicTranslucentTriangles.push_back(v);
                            v.position = p1;       terrainGizmo.dynamicTranslucentTriangles.push_back(v);
                        }
                    }

                    // 3D Center Manipulation Handle (sphere + normal-aligned shaft + cone arrow)
                    {
                        const glm::vec3 nrm = glm::normalize(m_TerrainEditor.hoverWorldNormal);
                        const glm::vec3 dir = isLower ? -nrm : nrm;
                        const glm::vec3 upRef = std::abs(dir.y) < 0.99f ? glm::vec3(0.0f, 1.0f, 0.0f) : glm::vec3(1.0f, 0.0f, 0.0f);
                        const glm::vec3 right = glm::normalize(glm::cross(upRef, dir));
                        const glm::vec3 fwd = glm::normalize(glm::cross(dir, right));
                        glm::mat4 basis(1.0f);
                        basis[0] = glm::vec4(right, 0.0f);
                        basis[1] = glm::vec4(dir, 0.0f);
                        basis[2] = glm::vec4(fwd, 0.0f);

                        const float handleScale = std::clamp(camDist * 0.075f, 0.45f, 4.5f);
                        const float hoverBoost = m_TerrainEditor.IsStroking() ? 1.0f : 0.35f;

                        GizmoPrimitiveInstance sphere;
                        sphere.meshType = GizmoMeshType::Sphere;
                        sphere.worldMatrix = glm::translate(glm::mat4(1.0f), m_TerrainEditor.hoverWorldPos)
                            * glm::scale(glm::mat4(1.0f), glm::vec3(handleScale * 0.14f));
                        sphere.color = primaryColor;
                        sphere.hoverFactor = hoverBoost;
                        sphere.shadingMode = 0u;
                        terrainGizmo.opaqueInstances.push_back(sphere);

                        const glm::vec3 shaftCenter = m_TerrainEditor.hoverWorldPos + nrm * (handleScale * 0.55f);
                        GizmoPrimitiveInstance shaft;
                        shaft.meshType = GizmoMeshType::Cylinder;
                        shaft.worldMatrix = glm::translate(glm::mat4(1.0f), shaftCenter)
                            * basis
                            * glm::scale(glm::mat4(1.0f), glm::vec3(handleScale * 0.045f, handleScale * 0.9f, handleScale * 0.045f));
                        shaft.color = primaryColor;
                        shaft.hoverFactor = hoverBoost;
                        shaft.shadingMode = 0u;
                        terrainGizmo.opaqueInstances.push_back(shaft);

                        const glm::vec3 conePos = isLower
                            ? (m_TerrainEditor.hoverWorldPos + nrm * (handleScale * 0.15f))
                            : (m_TerrainEditor.hoverWorldPos + nrm * (handleScale * 1.15f));
                        GizmoPrimitiveInstance cone;
                        cone.meshType = GizmoMeshType::Cone;
                        cone.worldMatrix = glm::translate(glm::mat4(1.0f), conePos)
                            * basis
                            * glm::scale(glm::mat4(1.0f), glm::vec3(handleScale * 0.16f, handleScale * 0.34f, handleScale * 0.16f));
                        cone.color = primaryColor;
                        cone.hoverFactor = hoverBoost;
                        cone.shadingMode = 0u;
                        terrainGizmo.opaqueInstances.push_back(cone);
                    }

                    renderer->SetGizmoDrawList(terrainGizmo);
                    return;
                }
            }

            renderer->ClearGizmoDrawList();
            return;
        }

        auto drawActiveColliderWireframe = [&]()
        {
            if (!m_Scene || m_ColliderEditEntityUUID == UUID(0) || m_ColliderEditType == CompType_Invalid)
                return;

            Entity editEntity = SceneManager::GetEntity(m_Scene, m_ColliderEditEntityUUID);
            if (!editEntity.IsValid() || !editEntity.HasComponent<TransformComponent>())
                return;

            auto &dbg = renderer->GetDebugRenderer();
            const auto &tr = editEntity.GetComponent<TransformComponent>();
            const glm::vec4 col(0.25f, 0.95f, 0.45f, 1.0f);
            if (m_ColliderEditType == CompType_BoxCollider && editEntity.HasComponent<BoxColliderComponent>())
            {
                const auto &bc = editEntity.GetComponent<BoxColliderComponent>();
                const glm::vec3 center = tr.world.translation + (tr.world.rotation * (bc.center * tr.world.scale));
                const glm::vec3 halfExt = glm::abs(bc.scale * tr.world.scale);
                dbg.DrawBox(center, halfExt, tr.world.rotation, col);
            }
            else if (m_ColliderEditType == CompType_SphereCollider && editEntity.HasComponent<SphereColliderComponent>())
            {
                const auto &sc = editEntity.GetComponent<SphereColliderComponent>();
                const glm::vec3 center = tr.world.translation + (tr.world.rotation * (sc.center * tr.world.scale));
                const float maxScale = std::max({ std::abs(tr.world.scale.x), std::abs(tr.world.scale.y), std::abs(tr.world.scale.z) });
                dbg.DrawWireSphere(center, sc.radius * maxScale, col);
            }
            else if (m_ColliderEditType == CompType_CapsuleCollider && editEntity.HasComponent<CapsuleColliderComponent>())
            {
                const auto &cc = editEntity.GetComponent<CapsuleColliderComponent>();
                const glm::vec3 center = tr.world.translation + (tr.world.rotation * (cc.center * tr.world.scale));
                const float r = cc.radius * std::max(std::abs(tr.world.scale.x), std::abs(tr.world.scale.z));
                const float hh = cc.height * 0.5f * std::abs(tr.world.scale.y);
                dbg.DrawCapsule(center, hh, r, tr.world.rotation, col);
            }
            else if (m_ColliderEditType == CompType_PlaneCollider && editEntity.HasComponent<PlaneColliderComponent>())
            {
                const auto &pc = editEntity.GetComponent<PlaneColliderComponent>();
                const glm::vec3 n = glm::normalize(tr.world.rotation * glm::vec3(0.0f, 1.0f, 0.0f));
                const glm::vec3 right = glm::normalize(tr.world.rotation * glm::vec3(1.0f, 0.0f, 0.0f)) * std::abs(pc.scale.x * tr.world.scale.x);
                const glm::vec3 fwd = glm::normalize(tr.world.rotation * glm::vec3(0.0f, 0.0f, 1.0f)) * std::abs(pc.scale.z * tr.world.scale.z);
                const glm::vec3 center = tr.world.translation;
                dbg.DrawLine(center - right - fwd, center + right - fwd, col);
                dbg.DrawLine(center + right - fwd, center + right + fwd, col);
                dbg.DrawLine(center + right + fwd, center - right + fwd, col);
                dbg.DrawLine(center - right + fwd, center - right - fwd, col);
                dbg.DrawArrow(center, center + n * 1.5f, 0.2f, glm::vec4(0.95f, 0.85f, 0.2f, 1.0f));
            }
        };

        drawActiveColliderWireframe();

        if (!m_Scene || m_Scene->IsPlaying() || m_SelectedEntities.empty() || m_Data.gizmoOp == GizmoOperation::NONE || !camera)
        {
            renderer->ClearGizmoDrawList();
            return;
        }

        Rect viewRect(globals::GEditor::EditorViewport.min, globals::GEditor::EditorViewport.min + globals::GEditor::EditorViewport.max);
        if (viewRect.GetSize().x <= 1.0f || viewRect.GetSize().y <= 1.0f)
        {
            const glm::uvec2 vpSize = camera->GetViewportSize();
            viewRect = Rect(glm::vec2(0.0f), glm::vec2(static_cast<float>(std::max(1u, vpSize.x)), static_cast<float>(std::max(1u, vpSize.y))));
        }

        GizmoInfo gizmoInfo;
        gizmoInfo.cameraView = camera->GetView();
        gizmoInfo.cameraProjection = camera->GetProjection();
        gizmoInfo.cameraPosition = camera->position;
        gizmoInfo.cameraForward = camera->GetForwardDirection();
        gizmoInfo.cameraType = camera->projectionType;
        gizmoInfo.viewRect = viewRect;
        if (ImGui::GetCurrentContext() != nullptr)
        {
            gizmoInfo.isSnapping = ImGui::GetIO().KeyCtrl;
        }

        switch (m_Gizmo.GetOperation())
        {
        default:
        case GizmoOperation::TRANSLATE: gizmoInfo.snapValue = m_ViewportData.snapValues[0]; break;
        case GizmoOperation::ROTATE:    gizmoInfo.snapValue = m_ViewportData.snapValues[1]; break;
        case GizmoOperation::SCALE:
        case GizmoOperation::BOUND_SIZING_2D:
        case GizmoOperation::BOUND_SIZING_3D:
            gizmoInfo.snapValue = m_ViewportData.snapValues[2];
            break;
        }

        m_Gizmo.SetInfo(gizmoInfo);

        if (m_SelectedEntities.size() > 1)
        {
            for (const auto &[uuid, e] : m_SelectedEntities)
            {
                if (IsEntityLockedPrefabChild(m_Scene, m_EditorLayer, e))
                {
                    renderer->ClearGizmoDrawList();
                    return;
                }
            }
            glm::vec3 pivot(0.0f);
            AABB sharedBounds(glm::vec3(0.0f), glm::vec3(1.0f));
            ComputeSharedGizmoPivotAndBounds(this, m_SelectedEntities, pivot, sharedBounds);
            m_Gizmo.BuildDrawList(glm::translate(glm::mat4(1.0f), pivot), sharedBounds);
        }
        else if (Entity entity = GetSelectedEntity(); entity.IsValid())
        {
            if (IsEntityLockedPrefabChild(m_Scene, m_EditorLayer, entity))
            {
                renderer->ClearGizmoDrawList();
                return;
            }
            m_Gizmo.BuildDrawList(entity.GetTransform().world.GetMatrix(), ComputeEntityLocalBounds(entity));
        }
        else
        {
            renderer->ClearGizmoDrawList();
            return;
        }

        renderer->SetGizmoDrawList(m_Gizmo.GetDrawList());
    }


    void ScenePanel::OnEvent(Event &event)
    {
        EventDispatcher dispatcher(event);

        // Dispatch key pressed first to check for unfocus hotkey
        dispatcher.Dispatch<KeyPressedEvent>(BIND_CLASS_EVENT_FN(ScenePanel::OnKeyPressedEvent));

        if (m_Scene && m_SceneFocused && m_Scene->IsPlaying())
        {
            event.Handled = true;
            return;
        }

        dispatcher.Dispatch<MouseScrolledEvent>(BIND_CLASS_EVENT_FN(ScenePanel::OnMouseScrolledEvent));
        dispatcher.Dispatch<JoystickConnectionEvent>(BIND_CLASS_EVENT_FN(ScenePanel::OnJoystickConnectionEvent));
    }

    bool ScenePanel::OnKeyPressedEvent(KeyPressedEvent &event)
    {
        const bool shiftPressed = InputSystem::IsModifierPressed(KeyMod::Shift)
            || InputSystem::IsModifierPressed(KeyMod::LeftShift)
            || InputSystem::IsModifierPressed(KeyMod::RightShift);

        if (m_Scene && m_Scene->IsRunning() && event.GetKeyCode() == Key::F1 && shiftPressed)
        {
            m_SceneFocused = false;
            m_SceneFocusCooldown = 10;
            InputSystem::SetCursorForceUnlocked(true);
            LOG_INFO("Scene play/simulate cursor force-unlocked (Shift + F1)");
            return true;
        }
        return false;
    }

    bool ScenePanel::OnMouseScrolledEvent(MouseScrolledEvent &event)
    {
        const bool hasSeparateGameplayView = m_EditorLayer && m_EditorLayer->GetState().gameplayViewportWindow && m_Data.sceneViewportGameplayVisible;
        const bool blockEditorCamera = m_Scene && m_Scene->IsPlaying() && !(hasSeparateGameplayView && !m_SceneFocused);
        if (!blockEditorCamera && m_Data.sceneViewportEditorVisible && !m_Gizmo.IsManipulating() && (m_IsHovered || m_EditorCameraMouseLocked))
        {
            m_EditorCamera.mouse.scroll.x += static_cast<int>(std::round(event.GetXOffset()));
            m_EditorCamera.mouse.scroll.y += static_cast<int>(std::round(event.GetYOffset()));
            return m_EditorCameraMouseLocked;
        }

        return false;
    }

    bool ScenePanel::OnJoystickConnectionEvent(JoystickConnectionEvent &event)
    {
        LOG_INFO(event.ToString());

        return false;
    }

    void ScenePanel::SetGizmoOperation(GizmoOperation op)
    {
        if (m_EditorCamera.GetNavigationMode() == EditorCamera::NavigationMode::Mode2D && op == GizmoOperation::BOUND_SIZING_3D)
        {
            op = GizmoOperation::BOUND_SIZING_2D;
        }

        m_Data.gizmoOp = op;
        m_Gizmo.SetOperation(op);
    }

    void ScenePanel::SetGizmoMode(GizmoMode mode)
    {
        m_Gizmo.SetMode(mode);
    }

    void ScenePanel::UpdateCameraInput(float deltaTime)
    {
        for (const Ref<Joystick> &j : JoystickManager::GetConnectedJoystick())
        {
            const glm::vec2 &camViewAxis = j->GetRightAxis();
            const glm::vec2 &camMoveAxis = j->GetLeftAxis();
            const glm::vec2 &l2r2 = j->GetTriggerAxis();

            // m_EditorCamera.yaw += deltaTime * camViewAxis.x;
            // m_EditorCamera.pitch += deltaTime * camViewAxis.y;

            // m_Camera.position += m_Camera.GetForwardDirection() * deltaTime * m_CameraData.moveSpeed * -camMoveAxis.y;
            // m_Camera.position += m_Camera.GetRightDirection() * deltaTime * m_CameraData.moveSpeed * camMoveAxis.x;

            // LOG_INFO(j->ToString());
        }

        const bool hasSeparateGameplayView = m_EditorLayer && m_EditorLayer->GetState().gameplayViewportWindow && m_Data.sceneViewportGameplayVisible;
        const bool blockEditorCamera = m_Scene && m_Scene->IsPlaying() && !(hasSeparateGameplayView && !m_SceneFocused);
        const SDL_MouseButtonFlags sdlButtons = SDL_GetMouseState(nullptr, nullptr);
        const bool sdlRmbMmbDown = (sdlButtons & (SDL_BUTTON_RMASK | SDL_BUTTON_MMASK)) != 0;
        const bool rmbMmbDown = (InputSystem::IsMouseButtonPressed(Mouse::ButtonRight) || InputSystem::IsMouseButtonPressed(Mouse::ButtonMiddle)) && sdlRmbMmbDown;
        const bool altDown = InputSystem::IsModifierPressed(KeyMod::LeftAlt) || InputSystem::IsModifierPressed(KeyMod::RightAlt);
        const bool altOrbitDrag = (m_EditorCamera.GetNavigationMode() == EditorCamera::NavigationMode::Fly)
            && altDown
            && ((InputSystem::IsMouseButtonPressed(Mouse::ButtonLeft) && (sdlButtons & SDL_BUTTON_LMASK) != 0)
                || (InputSystem::IsMouseButtonPressed(Mouse::ButtonRight) && (sdlButtons & SDL_BUTTON_RMASK) != 0));
        const bool cameraDragActive = rmbMmbDown || altOrbitDrag;

        if (!blockEditorCamera && m_Data.sceneViewportEditorVisible && !m_Gizmo.IsManipulating())
        {
            if (!m_EditorCameraMouseLocked && m_IsHovered && cameraDragActive)
            {
                m_EditorCameraMouseLocked = true;
                m_EditorCameraLockJustEngaged = true;
                InputSystem::SetCursorMode(CursorMode::Disabled);
            }
            else if (m_EditorCameraMouseLocked && !cameraDragActive)
            {
                m_EditorCameraMouseLocked = false;
                m_EditorCameraLockJustEngaged = false;
                InputSystem::ResetCursorState();
            }
        }
        else if (m_EditorCameraMouseLocked)
        {
            m_EditorCameraMouseLocked = false;
            m_EditorCameraLockJustEngaged = false;
            InputSystem::ResetCursorState();
        }

        m_EditorCamera.UpdateMouseState();
        if (m_EditorCameraLockJustEngaged)
        {
            m_EditorCamera.mouse.delta = glm::vec2(0.0f);
            m_EditorCameraLockJustEngaged = false;
        }

        if ((m_IsHovered || m_EditorCameraMouseLocked) && !m_Gizmo.IsManipulating())
        {
            switch (m_EditorCamera.GetNavigationMode())
            {
            case EditorCamera::NavigationMode::Fly:
            {
                glm::vec3 orbitPivot(0.0f);
                bool hasOrbitPivot = false;
                if (altOrbitDrag)
                {
                    Entity sel = GetSelectedEntity();
                    if (sel.IsValid() && sel.HasComponent<TransformComponent>())
                    {
                        hasOrbitPivot = true;
                        orbitPivot = sel.GetTransform().world.translation;
                        if (sel.HasComponent<StaticMeshComponent>())
                        {
                            const auto &smc = sel.GetComponent<StaticMeshComponent>();
                            if (smc.handle != AssetHandle(0) && glm::all(glm::isfinite(smc.worldAABB.min)) && glm::all(glm::isfinite(smc.worldAABB.max)))
                                orbitPivot = smc.worldAABB.GetCenter();
                        }
                        else if (sel.HasComponent<SkeletalMeshComponent>())
                        {
                            const auto &skc = sel.GetComponent<SkeletalMeshComponent>();
                            if (skc.handle != AssetHandle(0) && glm::all(glm::isfinite(skc.worldAABB.min)) && glm::all(glm::isfinite(skc.worldAABB.max)))
                                orbitPivot = skc.worldAABB.GetCenter();
                        }
                    }
                    m_EditorCamera.HandleFlyAltOrbit(deltaTime, orbitPivot, hasOrbitPivot);
                    m_EditorCamera.HandleZoom(deltaTime);
                }
                else
                {
                    m_EditorCamera.HandleFlyAltOrbit(deltaTime, orbitPivot, false);
                    m_EditorCamera.HandleFly(deltaTime);
                    m_EditorCamera.HandlePan(deltaTime);
                    m_EditorCamera.HandleZoom(deltaTime);
                }
                break;
            }
            case EditorCamera::NavigationMode::Mode2D:
                m_EditorCamera.HandlePan(deltaTime);
                m_EditorCamera.HandleZoom(deltaTime);
                break;
            case EditorCamera::NavigationMode::Orbit:
            default:
                m_EditorCamera.HandleOrbit(deltaTime);
                m_EditorCamera.HandlePan(deltaTime);
                m_EditorCamera.HandleZoom(deltaTime);
                break;
            }
        }
        m_EditorCamera.mouse.scroll = { 0, 0 };
        m_EditorCamera.ApplyInertia(deltaTime);
        m_EditorCamera.UpdateCameraPosition(deltaTime);
        m_EditorCamera.UpdateView();
    }

    void ScenePanel::DestroyEntity(Entity entity)
    {
        CommandManager::ExecuteCommand(CreateScope<EntityDestroyCommand>(m_Scene, entity));
        SetHierarchyDirty();
    }

    bool ScenePanel::MatchesHierarchyFilter(Entity entity, const std::string &filterLower) const
    {
        if (filterLower.empty())
            return true;

        if (!entity.IsValid())
            return false;

        if (stringutils::ToLower(entity.GetName()).find(filterLower) != std::string::npos)
            return true;

        const IDComponent &idComp = entity.GetComponent<IDComponent>();
        for (UUID childUUID : idComp.children)
        {
            Entity child = SceneManager::GetEntity(m_Scene, childUUID);
            if (child.IsValid() && MatchesHierarchyFilter(child, filterLower))
                return true;
        }
        return false;
    }

    std::vector<UUID> ScenePanel::GetOrderedSelectedUUIDs() const
    {
        std::vector<UUID> uuids;
        uuids.reserve(m_SelectedEntities.size());
        for (const auto &[uuid, e] : m_SelectedEntities)
        {
            if (uuid != UUID(0) && e.IsValid())
            {
                uuids.push_back(uuid);
            }
        }

        const auto visualOrder = BuildHierarchyVisualOrderMap(m_Scene);
        std::stable_sort(uuids.begin(), uuids.end(), [&visualOrder](UUID a, UUID b)
        {
            const auto itA = visualOrder.find(a);
            const auto itB = visualOrder.find(b);
            const size_t ordA = itA != visualOrder.end() ? itA->second : (std::numeric_limits<size_t>::max)();
            const size_t ordB = itB != visualOrder.end() ? itB->second : (std::numeric_limits<size_t>::max)();
            return ordA < ordB;
        });

        return uuids;
    }

    void ScenePanel::ApplySelectionInternal(const std::vector<UUID> &entityUUIDs, UUID trackingUUID)
    {
        m_SelectedEntities.clear();

        SceneRenderer *activeSceneRenderer = m_Scene ? m_Scene->GetSceneRenderer() : nullptr;
        if (activeSceneRenderer)
        {
            activeSceneRenderer->ClearSelectedEntities();
        }

        bool anyPrefabSelected = false;
        std::function<void(Entity)> selectSubtreeForOutline = [&](Entity cur)
        {
            if (!cur.IsValid() || !activeSceneRenderer)
                return;

            activeSceneRenderer->SetSelectedEntity(cur);
            const auto &idComp = cur.GetComponent<IDComponent>();
            for (UUID childUUID : idComp.children)
            {
                selectSubtreeForOutline(SceneManager::GetEntity(m_Scene, childUUID));
            }
        };

        if (m_Scene)
        {
            for (UUID uuid : entityUUIDs)
            {
                Entity e = SceneManager::GetEntity(m_Scene, uuid);
                if (e.IsValid())
                {
                    m_SelectedEntities[uuid] = e;
                    const bool entityIsPrefab = e.HasComponent<PrefabComponent>() || e.GetComponent<IDComponent>().IsInType(EntityType_Prefab);
                    if (entityIsPrefab)
                        anyPrefabSelected = true;

                    if (activeSceneRenderer)
                    {
                        if (entityIsPrefab)
                            selectSubtreeForOutline(e);
                        else
                            activeSceneRenderer->SetSelectedEntity(e);
                    }
                }
            }
        }

        if (activeSceneRenderer)
        {
            const glm::vec4 defaultOutlineColor(1.0f, 0.5f, 0.1f, 1.0f);
            activeSceneRenderer->SetSelectionOutlineColor(anyPrefabSelected ? UI::Accent::Prefab : defaultOutlineColor);
        }

        if (m_SelectedEntities.empty())
        {
            m_TrackingSelectedEntity = UUID(0);
            SetGizmoOperation(GizmoOperation::NONE);
            ClearColliderEditMode();
        }
        else if (trackingUUID != UUID(0) && m_SelectedEntities.contains(trackingUUID))
        {
            m_TrackingSelectedEntity = trackingUUID;
        }
        else
        {
            m_TrackingSelectedEntity = m_SelectedEntities.begin()->first;
        }

        if (m_ColliderEditEntityUUID != UUID(0) && m_ColliderEditEntityUUID != m_TrackingSelectedEntity)
        {
            ClearColliderEditMode();
        }

        if (m_EditorLayer)
        {
            m_EditorLayer->SetActiveInspectorEntity(m_TrackingSelectedEntity);
        }
    }

    void ScenePanel::SetColliderEditMode(UUID entityUUID, CompType colliderType)
    {
        if (m_ColliderEditEntityUUID == entityUUID && m_ColliderEditType == colliderType)
        {
            ClearColliderEditMode();
            return;
        }
        m_ColliderEditEntityUUID = entityUUID;
        m_ColliderEditType = colliderType;
    }

    void ScenePanel::ClearColliderEditMode()
    {
        m_ColliderEditEntityUUID = UUID(0);
        m_ColliderEditType = CompType_Invalid;
    }

    bool ScenePanel::IsEditingCollider(UUID entityUUID, CompType colliderType) const
    {
        return m_ColliderEditEntityUUID == entityUUID && m_ColliderEditType == colliderType;
    }

    void ScenePanel::SetSelectedEntities(const std::vector<UUID> &entityUUIDs, UUID trackingUUID, bool recordUndo)
    {
        std::vector<UUID> filteredNew;
        filteredNew.reserve(entityUUIDs.size());
        std::unordered_set<UUID> newSet;

        if (m_Scene)
        {
            for (UUID uuid : entityUUIDs)
            {
                if (uuid == UUID(0) || newSet.contains(uuid))
                    continue;

                if (SceneManager::GetEntity(m_Scene, uuid).IsValid())
                {
                    newSet.insert(uuid);
                    filteredNew.push_back(uuid);
                }
            }
        }

        const UUID resolvedTracking = (trackingUUID != UUID(0) && newSet.contains(trackingUUID))
            ? trackingUUID
            : (filteredNew.empty() ? UUID(0) : filteredNew.front());

        std::vector<UUID> oldUUIDs = GetOrderedSelectedUUIDs();
        const UUID oldTracking = m_TrackingSelectedEntity;

        std::unordered_set<UUID> oldSet(oldUUIDs.begin(), oldUUIDs.end());
        if (oldSet == newSet && oldTracking == resolvedTracking)
            return;

        ApplySelectionInternal(filteredNew, resolvedTracking);

        bool recordSelectionPref = true;
        if (m_EditorLayer)
        {
            if (auto activeProject = m_EditorLayer->GetActiveProject())
            {
                recordSelectionPref = activeProject->GetInfo().editorSettings.recordSelectionUndo;
            }
        }

        const bool shouldRecord = recordUndo && recordSelectionPref && m_Scene && !m_Scene->IsRunning() && !CommandManager::IsExecutingUndoRedo();
        if (shouldRecord)
        {
            std::string cmdName = "Clear Selection";
            if (filteredNew.size() == 1)
            {
                Entity e = SceneManager::GetEntity(m_Scene, filteredNew.front());
                cmdName = e.IsValid() ? ("Select " + e.GetName()) : "Select Entity";
            }
            else if (filteredNew.size() > 1)
            {
                cmdName = std::format("Select {} Entities", filteredNew.size());
            }

            const size_t extraMem = (oldUUIDs.size() + filteredNew.size()) * sizeof(UUID);
            ScenePanel *panel = this;
            Scene *expectedScene = m_Scene;

            CommandManager::AddCommand(CreateScope<LambdaCommand>(
                std::move(cmdName),
                [panel, expectedScene, filteredNew, resolvedTracking]()
                {
                    if (panel && panel->m_Scene == expectedScene)
                    {
                        panel->ApplySelectionInternal(filteredNew, resolvedTracking);
                    }
                },
                [panel, expectedScene, oldUUIDs, oldTracking]()
                {
                    if (panel && panel->m_Scene == expectedScene)
                    {
                        panel->ApplySelectionInternal(oldUUIDs, oldTracking);
                    }
                },
                extraMem));
        }
    }

    void ScenePanel::ClearSelection(bool recordUndo)
    {
        SetSelectedEntities({}, UUID(0), recordUndo);
    }

    Entity ScenePanel::SetSelectedEntity(Entity entity)
    {
        if (!entity.IsValid())
        {
            ClearSelection(true);
            return {};
        }

        const UUID targetUUID = entity.GetUUID();
        std::vector<UUID> nextUUIDs;
        UUID nextTracking = targetUUID;

        if (m_EditorLayer && m_EditorLayer->GetState().multiSelect)
        {
            nextUUIDs = GetOrderedSelectedUUIDs();
            auto it = std::find(nextUUIDs.begin(), nextUUIDs.end(), targetUUID);
            if (it != nextUUIDs.end())
            {
                nextUUIDs.erase(it);
                nextTracking = nextUUIDs.empty() ? UUID(0) : nextUUIDs.front();
            }
            else
            {
                nextUUIDs.push_back(targetUUID);
                nextTracking = targetUUID;
            }
        }
        else
        {
            nextUUIDs.push_back(targetUUID);
            nextTracking = targetUUID;
        }

        SetSelectedEntities(nextUUIDs, nextTracking, true);
        return m_SelectedEntities.contains(targetUUID) ? entity : GetSelectedEntity();
    }

    Entity ScenePanel::GetSelectedEntity()
    {
        if (m_TrackingSelectedEntity != UUID(0))
        {
            auto it = m_SelectedEntities.find(m_TrackingSelectedEntity);
            if (it != m_SelectedEntities.end() && it->second.IsValid())
                return it->second;
        }
        return m_SelectedEntities.empty() ? Entity{} : m_SelectedEntities.begin()->second;
    }

    Entity ScenePanel::CreateFolderInHierarchy(Entity parent)
    {
        if (!m_Scene)
            return {};

        ScopedCommandTransaction tx("Create Folder");
        Entity folder = SceneManager::CreateFolder(m_Scene, "Folder");
        if (folder.IsValid())
        {
            if (parent.IsValid())
            {
                SceneManager::MoveEntity(m_Scene, folder.GetUUID(), parent.GetUUID());
            }
            SetSelectedEntity(folder);
            SetHierarchyDirty();
        }
        return folder;
    }

    void ScenePanel::GroupSelectedEntitiesInFolder()
    {
        if (!m_Scene)
            return;

        std::vector<UUID> selected = FilterTopLevelUUIDs(m_Scene, GetOrderedSelectedUUIDs());
        if (selected.empty())
            return;

        ScopedCommandTransaction tx("Group in Folder");

        Entity firstSelected = SceneManager::GetEntity(m_Scene, selected.front());
        const UUID targetParent = firstSelected.IsValid() ? firstSelected.GetComponent<IDComponent>().parent : UUID(0);
        const size_t insertIdx = firstSelected.IsValid() ? SceneManager::GetSiblingIndex(m_Scene, selected.front()) : 0;

        Entity folder = SceneManager::CreateFolder(m_Scene, "Folder");
        if (!folder.IsValid())
            return;

        const UUID folderUUID = folder.GetUUID();
        {
            const UUID folderOldParent = folder.GetComponent<IDComponent>().parent;
            const size_t folderOldIdx = SceneManager::GetSiblingIndex(m_Scene, folderUUID);
            if (SceneManager::MoveEntity(m_Scene, folderUUID, targetParent, insertIdx))
            {
                const size_t folderNewIdx = SceneManager::GetSiblingIndex(m_Scene, folderUUID);
                if (!m_Scene->IsRunning() && (folderOldParent != targetParent || folderOldIdx != folderNewIdx))
                {
                    std::vector<HierarchyMoveEntry> entry = { { folderUUID, folderOldParent, folderOldIdx, targetParent, folderNewIdx } };
                    CommandManager::AddCommand(CreateScope<EntityHierarchyMoveCommand>(m_Scene, std::move(entry), "Place Group Folder"));
                }
            }
        }

        std::vector<HierarchyMoveEntry> moveEntries;
        for (UUID uuid : selected)
        {
            if (uuid == folderUUID || SceneManager::IsParent(m_Scene, folderUUID, uuid))
                continue;

            Entity e = SceneManager::GetEntity(m_Scene, uuid);
            if (!e.IsValid())
                continue;

            const UUID oldParent = e.GetComponent<IDComponent>().parent;
            const size_t oldIdx = SceneManager::GetSiblingIndex(m_Scene, uuid);
            if (SceneManager::MoveEntity(m_Scene, uuid, folderUUID, (std::numeric_limits<size_t>::max)()))
            {
                const size_t newIdx = SceneManager::GetSiblingIndex(m_Scene, uuid);
                moveEntries.push_back({ uuid, oldParent, oldIdx, folderUUID, newIdx });
            }
        }

        if (!moveEntries.empty() && !m_Scene->IsRunning())
        {
            CommandManager::AddCommand(CreateScope<EntityHierarchyMoveCommand>(m_Scene, std::move(moveEntries), "Group Entities"));
        }

        SetSelectedEntity(folder);
        SetHierarchyDirty();
    }

    void ScenePanel::DuplicateSelectedEntity()
    {
        if (!m_Scene)
            return;

        std::vector<UUID> toDuplicate = FilterTopLevelUUIDs(m_Scene, GetOrderedSelectedUUIDs());
        if (toDuplicate.empty())
            return;

        ScopedCommandTransaction tx(toDuplicate.size() > 1 ? "Duplicate Entities" : "Duplicate Entity");

        std::vector<UUID> duplicatedUUIDs;
        duplicatedUUIDs.reserve(toDuplicate.size());
        for (UUID uuid : toDuplicate)
        {
            Entity entity = SceneManager::GetEntity(m_Scene, uuid);
            if (!entity.IsValid())
                continue;

            Entity dup = SceneManager::DuplicateEntity(m_Scene, entity, true, true);
            if (dup.IsValid())
            {
                duplicatedUUIDs.push_back(dup.GetUUID());
            }
        }

        if (!duplicatedUUIDs.empty())
        {
            SetSelectedEntities(duplicatedUUIDs, duplicatedUUIDs.front(), true);
        }
        SetHierarchyDirty();
    }
}
