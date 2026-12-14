// Copyright (c) 2026 Evangelion Manuhutu | IGNITE STUDIO

#include "pch.hpp"
#include "inspector_component_registry.hpp"
#include "editor_layer.hpp"
#include "panels/content_browser_panel.hpp"
#include "ignite/asset/asset_manager.hpp"
#include "ignite/core/application.hpp"
#include "ignite/core/signal_bus.hpp"
#include "ignite/core/signals/asset_signal.hpp"
#include "ignite/graphics/texture.hpp"
#include "ignite/scene/scene_manager.hpp"
#include "ext/editor_ui.hpp"

#include <algorithm>

namespace ignite
{
    size_t CountDescendantsRecursive(Scene *scene, Entity entity)
    {
        if (!scene || !entity.IsValid())
            return 0;

        size_t count = 0;
        const auto &children = entity.GetComponent<IDComponent>().children;
        for (UUID childUUID : children)
        {
            Entity child = SceneManager::GetEntity(scene, childUUID);
            if (child.IsValid())
            {
                count += 1 + CountDescendantsRecursive(scene, child);
            }
        }
        return count;
    }

    NodeVisual GetComponentVisual(CompType type)
    {
        const auto &t = UI::GetTheme();
        switch (type)
        {
            case CompType_Transform:            return { ICON_LC_MOVE_3D, UI::Accent::Camera };
            case CompType_Rendering:            return { ICON_LC_EYE, t.foreground };
            case CompType_Camera:               return { ICON_LC_CAMERA, UI::Accent::Camera };
            case CompType_Widget:               return { ICON_LC_LAYOUT_TEMPLATE, UI::Accent::Widget };
            case CompType_Sprite2D:             return { ICON_LC_IMAGE, UI::Accent::Material };
            case CompType_Animator2D:           return { ICON_LC_CLAPPERBOARD, UI::Accent::Animation };
            case CompType_Circle2D:             return { ICON_LC_CIRCLE, UI::Accent::Material };
            case CompType_PointLight2D:         return { ICON_LC_LIGHTBULB, UI::Accent::Folder };
            case CompType_Text:                 return { ICON_LC_TYPE, UI::Accent::Widget };
            case CompType_StaticMesh:           return { ICON_LC_BOX, UI::Accent::Mesh };
            case CompType_SkeletalMesh:         return { ICON_LC_BONE, UI::Accent::Animation };
            case CompType_DirectionalLight:     return { ICON_LC_SUN, UI::Accent::Folder };
            case CompType_PointLight:           return { ICON_LC_LIGHTBULB, UI::Accent::Folder };
            case CompType_SpotLight:            return { ICON_LC_FLASHLIGHT, UI::Accent::Folder };
            case CompType_WorldEnvironment:     return { ICON_LC_GLOBE, UI::Accent::Environment };
            case CompType_IrradianceVolume:     return { ICON_LC_BOXES, UI::Accent::Environment };
            case CompType_ReflectionProbe:      return { ICON_LC_RADAR, UI::Accent::Camera };
            case CompType_Terrain:              return { ICON_LC_MOUNTAIN, UI::Accent::Environment };
            case CompType_Rigidbody:
            case CompType_Rigidbody2D:          return { ICON_LC_ACTIVITY, UI::Accent::Physics };
            case CompType_BoxCollider:
            case CompType_BoxCollider2D:        return { ICON_LC_SQUARE, UI::Accent::Physics };
            case CompType_SphereCollider:
            case CompType_CircleCollider2D:     return { ICON_LC_CIRCLE, UI::Accent::Physics };
            case CompType_CapsuleCollider:      return { ICON_LC_PILL, UI::Accent::Physics };
            case CompType_MeshCollider:         return { ICON_LC_SHIELD, UI::Accent::Physics };
            case CompType_PlaneCollider:        return { ICON_LC_LAYERS, UI::Accent::Physics };
            case CompType_HeightFieldCollider:  return { ICON_LC_MOUNTAIN_SNOW, UI::Accent::Physics };
            case CompType_CharacterController:  return { ICON_LC_PERSON_STANDING, UI::Accent::Physics };
            case CompType_PhysicsJoint:         return { ICON_LC_ANCHOR, UI::Accent::Physics };
            case CompType_AudioSource:          return { ICON_LC_VOLUME_2, UI::Accent::Audio };
            case CompType_AudioListener:        return { ICON_LC_HEADPHONES, UI::Accent::Audio };
            case CompType_ParticleSystem:       return { ICON_LC_SPARKLES, UI::Accent::Audio };
            case CompType_Script:               return { ICON_LC_FILE_CODE_2, UI::Accent::ScriptCS };
            case CompType_LuaScript:            return { ICON_LC_FILE_CODE, UI::Accent::ScriptLua };
            case CompType_Prefab:               return { ICON_LC_PACKAGE, UI::Accent::Prefab };
            case CompType_NetworkIdentity:      return { ICON_LC_NETWORK, UI::Accent::Network };
            case CompType_Vehicle:              return { ICON_LC_CAR, UI::Accent::Physics };
            case CompType_Ragdoll:              return { ICON_LC_PERSON_STANDING, UI::Accent::Physics };
            case CompType_NavMesh:              return { ICON_LC_MAP, UI::Accent::Environment };
            case CompType_NavAgent:             return { ICON_LC_COMPASS, UI::Accent::Environment };
            case CompType_BehaviorTree:         return { ICON_LC_GIT_BRANCH, UI::Accent::ScriptLua };
            case CompType_Decal:                return { ICON_LC_STAMP, UI::Accent::Material };
            default:                            return { ICON_LC_SLIDERS_HORIZONTAL, t.mutedForeground };
        }
    }

    NodeVisual GetComponentVisualByName(std::string_view name)
    {
        if (name == "Transform")            return GetComponentVisual(CompType_Transform);
        if (name == "Rendering")            return GetComponentVisual(CompType_Rendering);
        if (name == "Network Identity")     return GetComponentVisual(CompType_NetworkIdentity);
        if (name == "Prefab")               return GetComponentVisual(CompType_Prefab);
        if (name == "Widget")               return GetComponentVisual(CompType_Widget);
        if (name == "World Environment")    return GetComponentVisual(CompType_WorldEnvironment);
        if (name == "Directional Light")    return GetComponentVisual(CompType_DirectionalLight);
        if (name == "Point Light")          return GetComponentVisual(CompType_PointLight);
        if (name == "Spot Light")           return GetComponentVisual(CompType_SpotLight);
        if (name == "Irradiance Volume")    return GetComponentVisual(CompType_IrradianceVolume);
        if (name == "Reflection Probe")     return GetComponentVisual(CompType_ReflectionProbe);
        if (name == "Sprite 2D")            return GetComponentVisual(CompType_Sprite2D);
        if (name == "Animator 2D")          return GetComponentVisual(CompType_Animator2D);
        if (name == "Point Light 2D")       return GetComponentVisual(CompType_PointLight2D);
        if (name == "Circle 2D")            return GetComponentVisual(CompType_Circle2D);
        if (name == "Static Mesh")          return GetComponentVisual(CompType_StaticMesh);
        if (name == "Skeletal Mesh")        return GetComponentVisual(CompType_SkeletalMesh);
        if (name == "Camera")               return GetComponentVisual(CompType_Camera);
        if (name == "Rigid Body 2D")        return GetComponentVisual(CompType_Rigidbody2D);
        if (name == "Box Collider 2D")      return GetComponentVisual(CompType_BoxCollider2D);
        if (name == "Circle Collider 2D")   return GetComponentVisual(CompType_CircleCollider2D);
        if (name == "Rigid Body")           return GetComponentVisual(CompType_Rigidbody);
        if (name == "Box Collider")         return GetComponentVisual(CompType_BoxCollider);
        if (name == "Sphere Collider")      return GetComponentVisual(CompType_SphereCollider);
        if (name == "Capsule Collider")     return GetComponentVisual(CompType_CapsuleCollider);
        if (name == "Character Controller") return GetComponentVisual(CompType_CharacterController);
        if (name == "Mesh Collider")        return GetComponentVisual(CompType_MeshCollider);
        if (name == "Plane Collider")       return GetComponentVisual(CompType_PlaneCollider);
        if (name == "HeightField Collider") return GetComponentVisual(CompType_HeightFieldCollider);
        if (name == "Physics Joint")        return GetComponentVisual(CompType_PhysicsJoint);
        if (name == "Text")                 return GetComponentVisual(CompType_Text);
        if (name == "Audio Source")         return GetComponentVisual(CompType_AudioSource);
        if (name == "Audio Listener" || name == "AudioListener") return GetComponentVisual(CompType_AudioListener);
        if (name == "C# Script")            return GetComponentVisual(CompType_Script);
        if (name == "Lua Script")           return GetComponentVisual(CompType_LuaScript);
        if (name == "Terrain")              return GetComponentVisual(CompType_Terrain);
        if (name == "Particle System")      return GetComponentVisual(CompType_ParticleSystem);
        if (name == "Vehicle")              return GetComponentVisual(CompType_Vehicle);
        if (name == "Ragdoll")              return GetComponentVisual(CompType_Ragdoll);
        if (name == "NavMesh")              return GetComponentVisual(CompType_NavMesh);
        if (name == "Nav Agent")            return GetComponentVisual(CompType_NavAgent);
        if (name == "Behavior Tree")        return GetComponentVisual(CompType_BehaviorTree);
        if (name == "Decal")                return GetComponentVisual(CompType_Decal);
        return GetComponentVisual(CompType_Invalid);
    }

    NodeVisual GetEntityVisual(Entity entity, bool isOpen)
    {
        const auto &idComp = entity.GetComponent<IDComponent>();
        if (idComp.IsInType(EntityType_Folder))             return { isOpen ? ICON_LC_FOLDER_OPEN : ICON_LC_FOLDER, UI::Accent::Folder };
        if (idComp.IsInType(EntityType_Prefab) || (entity.HasComponent<PrefabComponent>() && entity.GetComponent<PrefabComponent>().isRoot))
            return { ICON_LC_PACKAGE, UI::Accent::Prefab };
        if (entity.HasComponent<CameraComponent>())         return GetComponentVisual(CompType_Camera);
        if (entity.HasComponent<DirectionalLightComponent>()) return GetComponentVisual(CompType_DirectionalLight);
        if (entity.HasComponent<PointLightComponent>())     return GetComponentVisual(CompType_PointLight);
        if (entity.HasComponent<SpotLightComponent>())      return GetComponentVisual(CompType_SpotLight);
        if (entity.HasComponent<PointLight2DComponent>())   return GetComponentVisual(CompType_PointLight2D);
        if (entity.HasComponent<WorldEnvironment>())        return GetComponentVisual(CompType_WorldEnvironment);
        if (entity.HasComponent<IrradianceVolumeComponent>()) return GetComponentVisual(CompType_IrradianceVolume);
        if (entity.HasComponent<ReflectionProbeComponent>()) return GetComponentVisual(CompType_ReflectionProbe);
        if (entity.HasComponent<TerrainComponent>())        return GetComponentVisual(CompType_Terrain);
        if (entity.HasComponent<ParticleSystemComponent>()) return GetComponentVisual(CompType_ParticleSystem);
        if (entity.HasComponent<AudioSourceComponent>())    return GetComponentVisual(CompType_AudioSource);
        if (entity.HasComponent<AudioListenerComponent>())  return GetComponentVisual(CompType_AudioListener);
        if (entity.HasComponent<SkeletalMeshComponent>())   return GetComponentVisual(CompType_SkeletalMesh);
        if (entity.HasComponent<StaticMeshComponent>())     return GetComponentVisual(CompType_StaticMesh);
        if (entity.HasComponent<WidgetComponent>())         return GetComponentVisual(CompType_Widget);
        if (entity.HasComponent<Sprite2DComponent>())       return GetComponentVisual(CompType_Sprite2D);
        if (entity.HasComponent<Circle2DComponent>())       return GetComponentVisual(CompType_Circle2D);
        if (entity.HasComponent<TextComponent>())           return GetComponentVisual(CompType_Text);
        if (entity.HasComponent<PrefabComponent>())
            return { ICON_LC_PACKAGE, UI::Accent::Prefab };
        return { ICON_LC_CIRCLE_DOT, UI::GetTheme().mutedForeground };
    }

    bool IsEntityLockedPrefabChild(Scene *scene, EditorLayer *editorLayer, Entity entity)
    {
        if (!scene || !entity.IsValid())
            return false;
        if (editorLayer && editorLayer->IsInPrefabIsolation())
            return false;
        return SceneManager::IsPrefabChild(scene, entity);
    }

    bool EntityHasCompType(Entity entity, CompType type)
    {
        switch (type)
        {
            case CompType_Camera:              return entity.HasComponent<CameraComponent>();
            case CompType_Sprite2D:            return entity.HasComponent<Sprite2DComponent>();
            case CompType_Animator2D:          return entity.HasComponent<Animator2DComponent>();
            case CompType_Circle2D:            return entity.HasComponent<Circle2DComponent>();
            case CompType_PointLight2D:        return entity.HasComponent<PointLight2DComponent>();
            case CompType_DirectionalLight:    return entity.HasComponent<DirectionalLightComponent>();
            case CompType_PointLight:          return entity.HasComponent<PointLightComponent>();
            case CompType_SpotLight:           return entity.HasComponent<SpotLightComponent>();
            case CompType_IrradianceVolume:    return entity.HasComponent<IrradianceVolumeComponent>();
            case CompType_ReflectionProbe:     return entity.HasComponent<ReflectionProbeComponent>();
            case CompType_Text:                return entity.HasComponent<TextComponent>();
            case CompType_Widget:              return entity.HasComponent<WidgetComponent>();
            case CompType_Rigidbody2D:         return entity.HasComponent<Rigidbody2DComponent>();
            case CompType_BoxCollider2D:       return entity.HasComponent<BoxCollider2DComponent>();
            case CompType_CircleCollider2D:    return entity.HasComponent<CircleCollider2DComponent>();
            case CompType_SkeletalMesh:        return entity.HasComponent<SkeletalMeshComponent>();
            case CompType_StaticMesh:          return entity.HasComponent<StaticMeshComponent>();
            case CompType_Rigidbody:           return entity.HasComponent<RigidbodyComponent>();
            case CompType_BoxCollider:         return entity.HasComponent<BoxColliderComponent>();
            case CompType_SphereCollider:      return entity.HasComponent<SphereColliderComponent>();
            case CompType_CapsuleCollider:     return entity.HasComponent<CapsuleColliderComponent>();
            case CompType_CharacterController: return entity.HasComponent<CharacterControllerComponent>();
            case CompType_MeshCollider:        return entity.HasComponent<MeshColliderComponent>();
            case CompType_PlaneCollider:       return entity.HasComponent<PlaneColliderComponent>();
            case CompType_Terrain:             return entity.HasComponent<TerrainComponent>();
            case CompType_HeightFieldCollider: return entity.HasComponent<HeightFieldColliderComponent>();
            case CompType_Prefab:              return entity.HasComponent<PrefabComponent>();
            case CompType_AudioSource:         return entity.HasComponent<AudioSourceComponent>();
            case CompType_AudioListener:       return entity.HasComponent<AudioListenerComponent>();
            case CompType_WorldEnvironment:    return entity.HasComponent<WorldEnvironment>();
            case CompType_Script:              return entity.HasComponent<ScriptComponent>();
            case CompType_LuaScript:           return entity.HasComponent<LuaScriptComponent>();
            case CompType_ParticleSystem:      return entity.HasComponent<ParticleSystemComponent>();
            case CompType_PhysicsJoint:        return entity.HasComponent<PhysicsJointComponent>();
            case CompType_NetworkIdentity:     return entity.HasComponent<NetworkIdentityComponent>();
            case CompType_Vehicle:             return entity.HasComponent<VehicleComponent>();
            case CompType_Ragdoll:             return entity.HasComponent<RagdollComponent>();
            case CompType_NavMesh:             return entity.HasComponent<NavMeshComponent>();
            case CompType_NavAgent:            return entity.HasComponent<NavAgentComponent>();
            case CompType_BehaviorTree:        return entity.HasComponent<BehaviorTreeComponent>();
            case CompType_Decal:               return entity.HasComponent<DecalComponent>();
            default:                           return false;
        }
    }

    void AddComponentByType(Scene *scene, Entity entity, CompType type, const std::string &compName)
    {
        auto addTyped = [&](auto dummy)
        {
            using CompT = std::decay_t<decltype(dummy)>;
            if (entity.HasComponent<CompT>())
                return;

            if (scene && !scene->IsRunning())
            {
                CommandManager::ExecuteCommand(CreateScope<ComponentAddCommand<CompT>>(scene, entity.GetUUID(), compName));
            }
            else
            {
                entity.AddComponent<CompT>();
            }
        };

        switch (type)
        {
            case CompType_Camera: addTyped(CameraComponent{}); break;
            case CompType_Sprite2D: addTyped(Sprite2DComponent{}); break;
            case CompType_Animator2D: addTyped(Animator2DComponent{}); break;
            case CompType_Circle2D: addTyped(Circle2DComponent{}); break;
            case CompType_PointLight2D: addTyped(PointLight2DComponent{}); break;
            case CompType_DirectionalLight: addTyped(DirectionalLightComponent{}); break;
            case CompType_PointLight: addTyped(PointLightComponent{}); break;
            case CompType_SpotLight: addTyped(SpotLightComponent{}); break;
            case CompType_IrradianceVolume: addTyped(IrradianceVolumeComponent{}); break;
            case CompType_ReflectionProbe: addTyped(ReflectionProbeComponent{}); break;
            case CompType_Text: addTyped(TextComponent{}); break;
            case CompType_Widget: addTyped(WidgetComponent{}); break;
            case CompType_Rigidbody2D: addTyped(Rigidbody2DComponent{}); break;
            case CompType_BoxCollider2D: addTyped(BoxCollider2DComponent{}); break;
            case CompType_CircleCollider2D: addTyped(CircleCollider2DComponent{}); break;
            case CompType_SkeletalMesh: addTyped(SkeletalMeshComponent{}); break;
            case CompType_StaticMesh: addTyped(StaticMeshComponent{}); break;
            case CompType_Rigidbody: addTyped(RigidbodyComponent{}); break;
            case CompType_BoxCollider: addTyped(BoxColliderComponent{}); break;
            case CompType_SphereCollider: addTyped(SphereColliderComponent{}); break;
            case CompType_CapsuleCollider: addTyped(CapsuleColliderComponent{}); break;
            case CompType_CharacterController: addTyped(CharacterControllerComponent{}); break;
            case CompType_MeshCollider: addTyped(MeshColliderComponent{}); break;
            case CompType_PlaneCollider: addTyped(PlaneColliderComponent{}); break;
            case CompType_Terrain: addTyped(TerrainComponent{}); break;
            case CompType_HeightFieldCollider: addTyped(HeightFieldColliderComponent{}); break;
            case CompType_Prefab: addTyped(PrefabComponent{}); break;
            case CompType_AudioSource: addTyped(AudioSourceComponent{}); break;
            case CompType_AudioListener: addTyped(AudioListenerComponent{}); break;
            case CompType_WorldEnvironment: addTyped(WorldEnvironment{}); break;
            case CompType_Script: addTyped(ScriptComponent{}); break;
            case CompType_LuaScript: addTyped(LuaScriptComponent{}); break;
            case CompType_ParticleSystem: addTyped(ParticleSystemComponent{}); break;
            case CompType_PhysicsJoint: addTyped(PhysicsJointComponent{}); break;
            case CompType_NetworkIdentity: addTyped(NetworkIdentityComponent{}); break;
            case CompType_Vehicle: addTyped(VehicleComponent{}); break;
            case CompType_Ragdoll: addTyped(RagdollComponent{}); break;
            case CompType_NavMesh: addTyped(NavMeshComponent{}); break;
            case CompType_NavAgent: addTyped(NavAgentComponent{}); break;
            case CompType_BehaviorTree: addTyped(BehaviorTreeComponent{}); break;
            case CompType_Decal: addTyped(DecalComponent{}); break;
            default: break;
        }
    }

    void InspectorContext::DrawRevealAssetButton(AssetHandle handle, const char *uniqueId) const
    {
        if (handle == AssetHandle(0) || !editorLayer)
            return;
        ImGui::SameLine(0.0f, 4.0f);
        if (UI::IconButton(uniqueId, ICON_LC_FOLDER_SEARCH, UI::ButtonVariant::Outline, UI::ButtonSize::IconSm, "Show in Content Browser"))
        {
            editorLayer->RevealAssetInContentBrowser(handle);
        }
    }

    void InspectorContext::DrawAssetSlotWithThumbnail(
        const char *label,
        AssetHandle handle,
        const char *emptyLabel,
        const char *fallbackIcon,
        const glm::vec4 &accentColor,
        const std::function<void(AssetHandle)> &onDrop,
        const std::function<void()> &onClear,
        const char *clearTooltip,
        const char *uniqueSuffix) const
    {
        if (!assetManager)
            return;

        Ref<Project> project = assetManager->LockActiveProject();
        const auto &theme = UI::GetTheme();
        const float scale = std::max(UI::GetDpiScale(), 1.0f);
        const float thumbSize = std::round(36.0f * scale);

        ImGui::PushID(uniqueSuffix);
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(label);
        ImGui::SameLine(UI::defColWidth);

        const ImVec2 wellMin = ImGui::GetCursorScreenPos();
        const ImVec2 wellMax(wellMin.x + thumbSize, wellMin.y + thumbSize);
        ImDrawList *drawList = ImGui::GetWindowDrawList();

        ImGui::InvisibleButton("##thumb_btn", ImVec2(thumbSize, thumbSize));
        const bool thumbHovered = ImGui::IsItemHovered();
        if (thumbHovered && handle != AssetHandle(0) && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
        {
            AssetMetaData meta = assetManager->GetMetaData(handle);
            if (meta.type != AssetType::Invalid)
            {
                Application::SubmitToMainThread([handle, meta]()
                {
                    SignalBus::Emit(AssetEditorOpenSignal{ handle, meta });
                });
            }
        }

        drawList->AddRectFilled(wellMin, wellMax, UI::ToU32(theme.inputBg), 2.0f);
        drawList->AddRect(wellMin, wellMax, UI::ToU32(thumbHovered ? theme.primary : theme.border), 2.0f, 0, 1.0f);

        Ref<Texture> thumb = ContentBrowserPanel::GetAssetThumbnail(handle, assetManager, project.get());
        if (thumb && thumb->GetShaderResourceView())
        {
            const float pad = 2.0f;
            drawList->AddImage(UI::GetTextureID(thumb),
                ImVec2(wellMin.x + pad, wellMin.y + pad),
                ImVec2(wellMax.x - pad, wellMax.y - pad));
        }
        else
        {
            const ImVec2 icSz = ImGui::CalcTextSize(fallbackIcon);
            drawList->AddText(
                ImVec2(wellMin.x + (thumbSize - icSz.x) * 0.5f, wellMin.y + (thumbSize - icSz.y) * 0.5f),
                UI::ToU32(accentColor), fallbackIcon);
        }
        drawList->AddRectFilled(ImVec2(wellMin.x, wellMax.y - 2.0f), wellMax, UI::ToU32(accentColor, 0.85f));

        if (ImGui::BeginDragDropTarget())
        {
            if (const ImGuiPayload *payload = ImGui::AcceptDragDropPayload(DND_PAYLOAD_CONTENT_BROWSER_ITEM))
            {
                LOG_ASSERT(payload->DataSize == sizeof(AssetHandle), "WRONG ITEM, that should be an asset handle");
                onDrop(*static_cast<AssetHandle *>(payload->Data));
            }
            ImGui::EndDragDropTarget();
        }

        ImGui::SameLine(0.0f, 8.0f);
        ImGui::BeginGroup();
        const std::string displayName = (handle != AssetHandle(0)) ? assetManager->GetAssetDisplayName(handle) : emptyLabel;
        ImGui::Button(displayName.c_str(), ImVec2(std::max(120.0f, ImGui::GetContentRegionAvail().x - (handle != AssetHandle(0) ? 60.0f : 4.0f)), thumbSize));
        if (ImGui::IsItemHovered() && handle != AssetHandle(0) && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
        {
            AssetMetaData meta = assetManager->GetMetaData(handle);
            if (meta.type != AssetType::Invalid)
            {
                Application::SubmitToMainThread([handle, meta]()
                {
                    SignalBus::Emit(AssetEditorOpenSignal{ handle, meta });
                });
            }
        }
        if (ImGui::BeginDragDropTarget())
        {
            if (const ImGuiPayload *payload = ImGui::AcceptDragDropPayload(DND_PAYLOAD_CONTENT_BROWSER_ITEM))
            {
                LOG_ASSERT(payload->DataSize == sizeof(AssetHandle), "WRONG ITEM, that should be an asset handle");
                onDrop(*static_cast<AssetHandle *>(payload->Data));
            }
            ImGui::EndDragDropTarget();
        }
        if (handle != AssetHandle(0))
        {
            DrawRevealAssetButton(handle, "##RevealSlot");
            ImGui::SameLine(0.0f, 4.0f);
            if (UI::IconButton("##ClearSlot", ICON_LC_X, UI::ButtonVariant::Outline, UI::ButtonSize::IconSm, clearTooltip))
            {
                onClear();
            }
        }
        ImGui::EndGroup();
        ImGui::PopID();
    }

    InspectorComponentRegistry &InspectorComponentRegistry::Get()
    {
        static InspectorComponentRegistry s_Instance;
        return s_Instance;
    }

    void InspectorComponentRegistry::Register(CompType type, const char *displayName, int order, std::function<void(InspectorContext &)> drawFn)
    {
        for (auto &entry : m_Entries)
        {
            if (entry.type == type)
            {
                entry.displayName = displayName;
                entry.order = order;
                entry.drawFn = std::move(drawFn);
                return;
            }
        }
        m_Entries.push_back({ type, displayName, order, std::move(drawFn) });
        std::stable_sort(m_Entries.begin(), m_Entries.end(), [](const ComponentDrawerEntry &a, const ComponentDrawerEntry &b)
        {
            return a.order < b.order;
        });
    }

    void InspectorComponentRegistry::EnsureBuiltInDrawersRegistered()
    {
        if (m_BuiltInRegistered)
            return;
        m_BuiltInRegistered = true;

        RegisterCoreComponentDrawers(*this);
        RegisterLightingComponentDrawers(*this);
        Register2DComponentDrawers(*this);
        RegisterMeshComponentDrawers(*this);
        RegisterCameraComponentDrawers(*this);
        RegisterPhysicsComponentDrawers(*this);
        RegisterAudioComponentDrawers(*this);
        RegisterScriptingComponentDrawers(*this);
        RegisterWorldComponentDrawers(*this);
    }

    void InspectorComponentRegistry::DrawAllComponents(InspectorContext &ctx)
    {
        EnsureBuiltInDrawersRegistered();
        for (const auto &entry : m_Entries)
        {
            if (entry.drawFn)
            {
                entry.drawFn(ctx);
            }
        }
    }
}
