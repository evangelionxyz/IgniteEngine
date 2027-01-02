// Copyright (c) 2026 Evangelion Manuhutu

#include "ignite_pch.hpp"

#include "scene_serializer.hpp"
#include "ignite/core/rust/serial.hpp"
#include "entity_serializer.hpp"
#include "ignite/scene/component.hpp"
#include "ignite/physics/2d/physics_2d_component.hpp"

#include "ignite/scripting/script_class.hpp"
#include "ignite/scripting/script_engine.hpp"

#include "ignite/project/project.hpp"
#include "ignite/core/device/device_manager.hpp"
#include "ignite/core/logger.hpp"
#include "ignite/graphics/objects/material.hpp"
#include "ignite/graphics/objects/material_2d.hpp"
#include "ignite/graphics/objects/environment.hpp"
#include "ignite/animation/skeleton.hpp"
#include "ignite/core/application.hpp"

#include "ignite/scene/entity.hpp"
#include "ignite/scene/scene_manager.hpp"

#include <nlohmann/json.hpp>
#include <glm/gtx/quaternion.hpp>
#include <glm/gtc/quaternion.hpp>

#include <ranges>

namespace ignite
{
    SceneSerializer::SceneSerializer(const Ref<Scene> &scene, Project *project)
        : m_Scene(scene), m_Project(project)
    {
    }

    bool SceneSerializer::Serialize(const std::filesystem::path &filepath)
    {
        if (!m_Scene || !m_Project)
            return false;

        Serializer sr(filepath);

        sr.BeginMap(); // START

        sr.BeginMap("Scene"); // scene file header
        sr.AddKeyValue<uint32_t>("Version", Application::GetVersion());
        sr.BeginSequence("Entities");

        SceneManager::SyncHierarchyOrder(m_Scene.get());

        std::unordered_set<UUID> serializedUUIDs;
        std::function<void(Entity)> serializeTree = [&](Entity entity)
        {
            if (!entity.IsValid())
                return;

            const IDComponent &idComp = entity.GetComponent<IDComponent>();
            if (serializedUUIDs.contains(idComp.uuid))
                return;

            serializedUUIDs.insert(idComp.uuid);
            EntitySerializer::SerializeEntity(sr, entity);

            for (UUID childUUID : idComp.children)
            {
                Entity child = SceneManager::GetEntity(m_Scene.get(), childUUID);
                serializeTree(child);
            }
        };

        for (UUID rootUUID : m_Scene->rootEntityOrder)
        {
            serializeTree(SceneManager::GetEntity(m_Scene.get(), rootUUID));
        }

        // Fallback for any unvisited entities not reachable from rootEntityOrder
        for (const auto &[uuid, e] : m_Scene->entities)
        {
            if (!serializedUUIDs.contains(uuid))
            {
                serializeTree(Entity { e, m_Scene.get() });
            }
        }

        sr.EndSequence(); // Entities
        sr.EndMap(); // scene

        sr.EndMap(); // END

#if 0
        // Example
        sr.BeginMap(); // START

        sr.BeginMap("Scene"); // scene file header

        sr.AddKeyValue<std::string>("Title", m_Scene->name);
        sr.AddKeyValue<std::string>("Version", ENGINE_VERSION);

        sr.BeginSequence("Entities");


        // entities sequence
        for (int i = 0; i < 10; ++i)
        {
            sr.BeginMap(); // START Entity
            {
                sr.AddKeyValue<std::string>("ID", "ENTITY_ID");
                sr.AddKeyValue<std::string>("Type", "ENTITY_TYPE");
                sr.AddKeyValue<std::string>("Parent", "PARENT_ID");
                sr.BeginMap("Component A");
                {
                    sr.AddKeyValue("Var A", "value");
                    sr.AddKeyValue("Var B", "value");

                    sr.BeginSequence("List Var");
                    {
                        sr.BeginMap();
                        {
                            sr.AddKeyValue("List Var A", "value");
                            sr.AddKeyValue("List Var B", "value");
                        }
                        sr.EndMap();
                    }
                    sr.EndSequence();
                }
                sr.EndMap();
            }
            sr.EndMap(); // END Entity
        }

        sr.EndSequence(); // Entities
        sr.EndMap(); // scene

        sr.EndMap(); // END

#endif
        const bool ok = sr.SerializeBinary(AssetType::Scene, m_Scene ? m_Scene->handle : AssetHandle(0), 1, true);
        if (ok)
        {
            // Scene should be not dirty
            m_Scene->SetDirtyFlag(false);
        }
        return ok;
    }

    Ref<Scene> SceneSerializer::Deserialize(const std::filesystem::path &filepath, Project *project)
    {
        if (!std::filesystem::exists(filepath))
        {
            LOG_ERROR("[Scene SR] File does not exists!\n{}", filepath.generic_string());
            return nullptr;
        }

        LOG_ASSERT(project, "[Scene SR] Invalid project");

        JsonNode sceneFileNode = Serializer::Deserialize(filepath);
        JsonNode sceneNode = sceneFileNode["Scene"];

        LOG_ASSERT(sceneNode, "[Scene SR] Invalid scene file");
        if (!sceneNode)
            return nullptr;

        Ref<Scene> desScene = Scene::Create(project);


        std::unordered_map<UUID, uint32_t> orderMap;
        uint32_t seqIdx = 0;
        for (JsonNode entityNode : sceneNode["Entities"])
        {
            Entity desEntity = EntitySerializer::DeserializeEntity(entityNode, desScene.get(), project);
            if (desEntity.IsValid())
            {
                const uint32_t orderVal = entityNode["Order"] ? entityNode["Order"].as<uint32_t>(seqIdx) : seqIdx;
                orderMap[desEntity.GetUUID()] = orderVal;
            }
            ++seqIdx;
        }

        // Clear and rebuild ordered root and parent->children lists
        desScene->rootEntityOrder.clear();
        for (const auto &[uuid, e] : desScene->entities)
        {
            Entity entity { e, desScene.get() };
            entity.GetComponent<IDComponent>().children.clear();
        }

        for (const auto &[uuid, e] : desScene->entities)
        {
            Entity entity { e, desScene.get() };
            const UUID parentUUID = entity.GetParentUUID();
            if (parentUUID != UUID(0))
            {
                Entity parent = SceneManager::GetEntity(desScene.get(), parentUUID);
                if (parent.IsValid())
                {
                    parent.GetComponent<IDComponent>().AddChild(uuid);
                }
                else
                {
                    entity.GetComponent<IDComponent>().parent = UUID(0);
                    desScene->rootEntityOrder.push_back(uuid);
                }
            }
            else
            {
                desScene->rootEntityOrder.push_back(uuid);
            }
        }

        auto sortByOrder = [&orderMap](std::vector<UUID> &list)
        {
            std::stable_sort(list.begin(), list.end(), [&orderMap](UUID a, UUID b)
            {
                const auto itA = orderMap.find(a);
                const auto itB = orderMap.find(b);
                const uint32_t ordA = itA != orderMap.end() ? itA->second : (std::numeric_limits<uint32_t>::max)();
                const uint32_t ordB = itB != orderMap.end() ? itB->second : (std::numeric_limits<uint32_t>::max)();
                return ordA < ordB;
            });
        };

        sortByOrder(desScene->rootEntityOrder);
        for (const auto &[uuid, e] : desScene->entities)
        {
            Entity entity { e, desScene.get() };
            sortByOrder(entity.GetComponent<IDComponent>().children);
        }
        SceneManager::SyncHierarchyOrder(desScene.get());

        desScene->SetDirtyFlag(false);
        return desScene;
    }

    using json = nlohmann::ordered_json;

    std::string SceneSerializer::DeserializeHierarchyJson(const std::filesystem::path &filepath)
    {
        // Delegate to fast Rust serde_json serializer
        std::string rustPath = filepath.string();
        if (std::vector<char> buffer(2 * 1024 * 1024); ::ignite::rust::Serial::DeserializeSceneHierarchyJson(rustPath.c_str(), buffer.data(), buffer.size()) == IgniteResult_Ok)
        {
            return std::string(buffer.data());
        }

        if (!std::filesystem::exists(filepath))
        {
            LOG_ERROR("[SceneSerializer] File does not exist: {}", filepath.generic_string());
            return "[]";
        }

        JsonNode sceneFileNode;
        try
        {
            sceneFileNode = Serializer::Deserialize(filepath);
        }
        catch (const std::exception &e)
        {
            LOG_ERROR("[SceneSerializer] Failed to parse scene JSON: {}", e.what());
            return "[]";
        }

        JsonNode sceneNode = sceneFileNode["Scene"];
        if (!sceneNode || !sceneNode["Entities"])
        {
            return "[]";
        }

        struct EntityEntry
        {
            uint64_t id = 0;
            std::string name = "Entity";
            uint64_t parent = 0;
            bool isActive = true;
            std::vector<json> components;
            std::vector<uint64_t> declaredChildren;
            std::vector<uint64_t> childIds;
        };

        std::unordered_map<uint64_t, EntityEntry> entries;
        std::vector<uint64_t> rootIds;
        std::vector<uint64_t> allIdsInOrder;

        for (JsonNode entityNode : sceneNode["Entities"])
        {
            EntityEntry entry;
            if (entityNode["ID"])
            {
                entry.id = entityNode["ID"].as<uint64_t>(0);
            }
            if (entityNode["Name"])
            {
                entry.name = entityNode["Name"].as<std::string>("Entity");
            }
            if (entityNode["Parent"])
            {
                entry.parent = entityNode["Parent"].as<uint64_t>(0);
            }

            // Transform
            if (entityNode["Transform"])
            {
                JsonNode tNode = entityNode["Transform"];
                glm::vec3 pos = tNode["LocalTranslation"]
                    ? tNode["LocalTranslation"].as<glm::vec3>(glm::vec3(0.0f))
                    : (tNode["WorldTranslation"]
                        ? tNode["WorldTranslation"].as<glm::vec3>(glm::vec3(0.0f))
                        : glm::vec3(0.0f));

                glm::vec3 rot(0.0f);
                if (tNode["LocalRotation"])
                {
                    try {
                        glm::quat q = tNode["LocalRotation"].as<glm::quat>();
                        rot = glm::degrees(glm::eulerAngles(q));
                    }
                    catch (...) {
                        try {
                            rot = tNode["LocalRotation"].as<glm::vec3>(glm::vec3(0.0f));
                        }
                        catch (...) {}
                    }
                }
                else if (tNode["WorldRotation"])
                {
                    try {
                        glm::quat q = tNode["WorldRotation"].as<glm::quat>();
                        rot = glm::degrees(glm::eulerAngles(q));
                    }
                    catch (...) {
                        try {
                            rot = tNode["WorldRotation"].as<glm::vec3>(glm::vec3(0.0f));
                        }
                        catch (...) {}
                    }
                }

                glm::vec3 scl = tNode["LocalScale"]
                    ? tNode["LocalScale"].as<glm::vec3>(glm::vec3(1.0f))
                    : (tNode["WorldScale"]
                        ? tNode["WorldScale"].as<glm::vec3>(glm::vec3(1.0f))
                        : glm::vec3(1.0f));

                json c;
                c["type"] = "Transform";
                c["displayName"] = "Transform";
                c["position"] = { pos.x, pos.y, pos.z };
                c["rotation"] = { rot.x, rot.y, rot.z };
                c["scale"] = { scl.x, scl.y, scl.z };
                entry.components.push_back(c);
            }

            // Camera
            if (entityNode["Camera"])
            {
                JsonNode cNode = entityNode["Camera"];
                int proj = cNode["ProjectionType"] ? cNode["ProjectionType"].as<int>(1)
                    : (cNode["Projection"] ? cNode["Projection"].as<int>(1) : 1);
                float fov = cNode["Fov"] ? cNode["Fov"].as<float>(60.0f) : 60.0f;
                float nearP = cNode["NearClip"] ? cNode["NearClip"].as<float>(0.1f)
                    : (cNode["Near"] ? cNode["Near"].as<float>(0.1f) : 0.1f);
                float farP = cNode["FarClip"] ? cNode["FarClip"].as<float>(1000.0f)
                    : (cNode["Far"] ? cNode["Far"].as<float>(1000.0f) : 1000.0f);
                float orthoSize = cNode["OrthoSize"] ? cNode["OrthoSize"].as<float>(10.0f) : 10.0f;

                json c;
                c["type"] = "Camera";
                c["displayName"] = "Camera";
                c["isPerspective"] = (proj == 1);
                c["fov"] = fov;
                c["near"] = nearP;
                c["far"] = farP;
                c["orthoSize"] = orthoSize;
                entry.components.push_back(c);
            }

            // DirectionalLight
            if (entityNode["DirectionalLight"])
            {
                JsonNode lNode = entityNode["DirectionalLight"];
                glm::vec4 color = lNode["Color"] ? lNode["Color"].as<glm::vec4>(glm::vec4(1.0f)) : glm::vec4(1.0f);
                float intensity = lNode["Intensity"] ? lNode["Intensity"].as<float>(1.0f) : 1.0f;

                json c;
                c["type"] = "DirectionalLight";
                c["displayName"] = "Directional Light";
                c["color"] = { color.r, color.g, color.b };
                c["intensity"] = intensity;
                entry.components.push_back(c);
            }

            // PointLight
            if (entityNode["PointLight"])
            {
                JsonNode lNode = entityNode["PointLight"];
                glm::vec4 color = lNode["Color"] ? lNode["Color"].as<glm::vec4>(glm::vec4(1.0f)) : glm::vec4(1.0f);
                float intensity = lNode["Intensity"] ? lNode["Intensity"].as<float>(1.0f) : 1.0f;
                float range = lNode["Range"] ? lNode["Range"].as<float>(10.0f) : 10.0f;

                json c;
                c["type"] = "PointLight";
                c["displayName"] = "Point Light";
                c["color"] = { color.r, color.g, color.b };
                c["intensity"] = intensity;
                c["range"] = range;
                entry.components.push_back(c);
            }

            // SpotLight
            if (entityNode["SpotLight"])
            {
                JsonNode lNode = entityNode["SpotLight"];
                glm::vec4 color = lNode["Color"] ? lNode["Color"].as<glm::vec4>(glm::vec4(1.0f)) : glm::vec4(1.0f);
                float intensity = lNode["Intensity"] ? lNode["Intensity"].as<float>(1.0f) : 1.0f;
                float range = lNode["Range"] ? lNode["Range"].as<float>(10.0f) : 10.0f;

                json c;
                c["type"] = "SpotLight";
                c["displayName"] = "Spot Light";
                c["color"] = { color.r, color.g, color.b };
                c["intensity"] = intensity;
                c["range"] = range;
                entry.components.push_back(c);
            }

            // Sprite2D
            if (entityNode["Sprite2D"])
            {
                JsonNode sNode = entityNode["Sprite2D"];
                glm::vec4 color = sNode["Color"] ? sNode["Color"].as<glm::vec4>(glm::vec4(1.0f)) : glm::vec4(1.0f);

                json c;
                c["type"] = "Sprite2D";
                c["displayName"] = "Sprite 2D";
                c["color"] = { color.r, color.g, color.b, color.a };
                entry.components.push_back(c);
            }

            // Circle2D
            if (entityNode["Circle2D"])
            {
                JsonNode sNode = entityNode["Circle2D"];
                glm::vec4 color = sNode["Color"] ? sNode["Color"].as<glm::vec4>(glm::vec4(1.0f)) : glm::vec4(1.0f);

                json c;
                c["type"] = "Circle2D";
                c["displayName"] = "Circle 2D";
                c["color"] = { color.r, color.g, color.b, color.a };
                entry.components.push_back(c);
            }

            // StaticMesh
            if (entityNode["StaticMesh"])
            {
                json c;
                c["type"] = "StaticMesh";
                c["displayName"] = "Static Mesh";
                entry.components.push_back(c);
            }

            // SkeletalMesh
            if (entityNode["SkeletalMesh"])
            {
                json c;
                c["type"] = "SkeletalMesh";
                c["displayName"] = "Skeletal Mesh";
                entry.components.push_back(c);
            }

            // Rigidbody
            if (entityNode["Rigidbody"])
            {
                JsonNode rbNode = entityNode["Rigidbody"];
                float mass = rbNode["Mass"] ? rbNode["Mass"].as<float>(1.0f) : 1.0f;

                json c;
                c["type"] = "Rigidbody";
                c["displayName"] = "Rigid Body";
                c["mass"] = mass;
                entry.components.push_back(c);
            }

            // BoxCollider
            if (entityNode["BoxCollider"])
            {
                json c;
                c["type"] = "BoxCollider";
                c["displayName"] = "Box Collider";
                entry.components.push_back(c);
            }

            // SphereCollider
            if (entityNode["SphereCollider"])
            {
                json c;
                c["type"] = "SphereCollider";
                c["displayName"] = "Sphere Collider";
                entry.components.push_back(c);
            }

            // CapsuleCollider
            if (entityNode["CapsuleCollider"])
            {
                json c;
                c["type"] = "CapsuleCollider";
                c["displayName"] = "Capsule Collider";
                entry.components.push_back(c);
            }

            // MeshCollider
            if (entityNode["MeshCollider"])
            {
                json c;
                c["type"] = "MeshCollider";
                c["displayName"] = "Mesh Collider";
                entry.components.push_back(c);
            }

            // MeshCollider
            if (entityNode["PlaneCollider"])
            {
                json c;
                c["type"] = "PlaneCollider";
                c["displayName"] = "Plane Collider";
                entry.components.push_back(c);
            }

            // AudioSource
            if (entityNode["AudioSource"])
            {
                json c;
                c["type"] = "AudioSource";
                c["displayName"] = "Audio Source";
                entry.components.push_back(c);
            }

            // Script
            if (entityNode["Script"])
            {
                json c;
                c["type"] = "Script";
                c["displayName"] = "Script";
                entry.components.push_back(c);
            }

            if (entityNode["LuaScript"])
            {
                json c;
                c["type"] = "LuaScript";
                c["displayName"] = "Lua Script";
                c["scriptPath"] = entityNode["LuaScript"]["ScriptPath"].as<std::string>();
                entry.components.push_back(c);
            }

            // WorldEnvironment
            if (entityNode["WorldEnvironment"])
            {
                json c;
                c["type"] = "WorldEnvironment";
                c["displayName"] = "World Environment";
                entry.components.push_back(c);
            }

            // CharacterController
            if (entityNode["CharacterController"])
            {
                json c;
                c["type"] = "CharacterController";
                c["displayName"] = "Character Controller";
                entry.components.push_back(c);
            }

            // PhysicsJoint
            if (JsonNode pj = entityNode["PhysicsJoint"])
            {
                json c;
                c["type"] = "PhysicsJoint";
                c["displayName"] = "Physics Joint";
                if (auto n = pj["Type"]) c["jointType"] = n.as<std::string>();
                if (auto n = pj["ConnectedEntity"]) c["connectedEntity"] = n.as<uint64_t>();
                entry.components.push_back(c);
            }

            entries[entry.id] = std::move(entry);
            allIdsInOrder.push_back(entry.id);
        }

        // Build parent-child tree
        for (uint64_t id : allIdsInOrder)
        {
            auto &entry = entries[id];
            if (entry.parent != 0 && entries.find(entry.parent) != entries.end())
            {
                entries[entry.parent].childIds.push_back(id);
            }
            else
            {
                rootIds.push_back(id);
            }
        }

        std::function<json(uint64_t)> buildNode = [&](uint64_t id) -> json
            {
                const auto &e = entries[id];
                json node;
                node["id"] = std::to_string(e.id);
                node["rawId"] = e.id;
                node["name"] = e.name;
                if (e.parent != 0)
                    node["parentId"] = std::to_string(e.parent);
                else
                    node["parentId"] = nullptr;
                node["isActive"] = e.isActive;
                node["components"] = e.components;

                json children = json::array();
                for (uint64_t childId : e.childIds)
                {
                    children.push_back(buildNode(childId));
                }
                node["children"] = children;
                return node;
            };

        json rootArray = json::array();
        for (uint64_t id : rootIds)
        {
            rootArray.push_back(buildNode(id));
        }

        return rootArray.dump();
    }

    std::string SceneSerializer::GetSceneHierarchyJson(Scene *scene)
    {
        if (!scene || !scene->registry)
        {
            return "[]";
        }

        struct EntityEntry
        {
            uint64_t id = 0;
            std::string name = "Entity";
            uint64_t parent = 0;
            bool isActive = true;
            std::vector<json> components;
            std::vector<uint64_t> declaredChildren;
            std::vector<uint64_t> childIds;
        };

        std::unordered_map<uint64_t, EntityEntry> entries;
        std::vector<uint64_t> rootIds;
        std::vector<uint64_t> allIdsInOrder;

        auto view = scene->registry->view<IDComponent>();
        for (auto entityHandle : view)
        {
            Entity entity{ entityHandle, scene };
            const IDComponent &idComp = entity.GetComponent<IDComponent>();

            EntityEntry entry;
            entry.id = static_cast<uint64_t>(idComp.uuid);
            entry.name = idComp.name;
            entry.parent = static_cast<uint64_t>(idComp.parent);
            entry.declaredChildren.reserve(idComp.children.size());
            for (const UUID &ch : idComp.children)
            {
                entry.declaredChildren.push_back(static_cast<uint64_t>(ch));
            }
            if (entity.HasComponent<RenderingComponent>())
            {
                entry.isActive = entity.GetComponent<RenderingComponent>().visible;
            }

            // Transform
            if (entity.HasComponent<TransformComponent>())
            {
                const auto &comp = entity.GetComponent<TransformComponent>();
                json c;
                c["type"] = "Transform";
                c["displayName"] = "Transform";
                c["position"] = { comp.local.translation.x, comp.local.translation.y, comp.local.translation.z };
                glm::vec3 eulerRot = glm::degrees(glm::eulerAngles(comp.local.rotation));
                c["rotation"] = { eulerRot.x, eulerRot.y, eulerRot.z };
                c["scale"] = { comp.local.scale.x, comp.local.scale.y, comp.local.scale.z };
                entry.components.push_back(c);
            }

            // Camera
            if (entity.HasComponent<CameraComponent>())
            {
                const auto &comp = entity.GetComponent<CameraComponent>();
                json c;
                c["type"] = "Camera";
                c["displayName"] = "Camera";
                c["isPerspective"] = (comp.camera.projectionType == ProjectionType::Perspective);
                c["fov"] = comp.camera.fov;
                c["near"] = comp.camera.nearPlane;
                c["far"] = comp.camera.farPlane;
                c["orthoSize"] = comp.camera.orthoSize;
                entry.components.push_back(c);
            }

            // Directional Light
            if (entity.HasComponent<DirectionalLightComponent>())
            {
                const auto &comp = entity.GetComponent<DirectionalLightComponent>();
                json c;
                c["type"] = "DirectionalLight";
                c["displayName"] = "Directional Light";
                c["color"] = { comp.color.r, comp.color.g, comp.color.b, comp.color.a };
                c["intensity"] = comp.intensity;
                c["shadowDistance"] = comp.shadowDistance;
                c["castShadows"] = comp.cascadeShadow;
                entry.components.push_back(c);
            }

            // Point Light
            if (entity.HasComponent<PointLightComponent>())
            {
                const auto &comp = entity.GetComponent<PointLightComponent>();
                json c;
                c["type"] = "PointLight";
                c["displayName"] = "Point Light";
                c["color"] = { comp.color.r, comp.color.g, comp.color.b, comp.color.a };
                c["intensity"] = comp.intensity;
                c["range"] = comp.range;
                c["enabled"] = comp.enabled;
                entry.components.push_back(c);
            }

            // Spot Light
            if (entity.HasComponent<SpotLightComponent>())
            {
                const auto &comp = entity.GetComponent<SpotLightComponent>();
                json c;
                c["type"] = "SpotLight";
                c["displayName"] = "Spot Light";
                c["color"] = { comp.color.r, comp.color.g, comp.color.b, comp.color.a };
                c["intensity"] = comp.intensity;
                c["range"] = comp.range;
                c["innerCone"] = comp.innerConeAngle;
                c["outerCone"] = comp.outerConeAngle;
                c["enabled"] = comp.enabled;
                entry.components.push_back(c);
            }

            // Point Light 2D
            if (entity.HasComponent<PointLight2DComponent>())
            {
                const auto &comp = entity.GetComponent<PointLight2DComponent>();
                json c;
                c["type"] = "PointLight2D";
                c["displayName"] = "Point Light 2D";
                c["color"] = { comp.color.r, comp.color.g, comp.color.b, comp.color.a };
                c["radius"] = comp.radius;
                c["intensity"] = comp.intensity;
                c["enabled"] = comp.enabled;
                entry.components.push_back(c);
            }

            // Sprite2D
            if (entity.HasComponent<Sprite2DComponent>())
            {
                const auto &comp = entity.GetComponent<Sprite2DComponent>();
                json c;
                c["type"] = "Sprite2D";
                c["displayName"] = "Sprite 2D";
                c["color"] = { comp.color.r, comp.color.g, comp.color.b, comp.color.a };
                c["tiling"] = { comp.tilingFactor.x, comp.tilingFactor.y };
                c["flipX"] = comp.flipX;
                c["flipY"] = comp.flipY;
                entry.components.push_back(c);
            }

            // Circle2D
            if (entity.HasComponent<Circle2DComponent>())
            {
                const auto &comp = entity.GetComponent<Circle2DComponent>();
                json c;
                c["type"] = "Circle2D";
                c["displayName"] = "Circle 2D";
                c["color"] = { comp.color.r, comp.color.g, comp.color.b, comp.color.a };
                c["thickness"] = comp.thickness;
                c["fade"] = comp.fade;
                entry.components.push_back(c);
            }

            // StaticMesh
            if (entity.HasComponent<StaticMeshComponent>())
            {
                json c;
                c["type"] = "StaticMesh";
                c["displayName"] = "Static Mesh";
                entry.components.push_back(c);
            }

            // SkeletalMesh
            if (entity.HasComponent<SkeletalMeshComponent>())
            {
                json c;
                c["type"] = "SkeletalMesh";
                c["displayName"] = "Skeletal Mesh";
                entry.components.push_back(c);
            }

            // Rigidbody
            if (entity.HasComponent<RigidbodyComponent>())
            {
                const auto &comp = entity.GetComponent<RigidbodyComponent>();
                json c;
                c["type"] = "Rigidbody";
                c["displayName"] = "Rigid Body";
                c["bodyType"] = static_cast<int>(comp.bodyType);
                c["mass"] = comp.mass;
                c["linearDamping"] = comp.linearDamping;
                c["angularDamping"] = comp.angularDamping;
                c["friction"] = comp.friction;
                c["restitution"] = comp.restitution;
                c["useGravity"] = comp.useGravity;
                entry.components.push_back(c);
            }

            // Rigidbody2D
            if (entity.HasComponent<Rigidbody2DComponent>())
            {
                const auto &comp = entity.GetComponent<Rigidbody2DComponent>();
                json c;
                c["type"] = "Rigidbody2D";
                c["displayName"] = "Rigid Body 2D";
                c["bodyType"] = static_cast<int>(comp.bodyType);
                c["gravityScale"] = comp.gravityScale;
                c["linearDamping"] = comp.linearDamping;
                c["angularDamping"] = comp.angularDamping;
                c["fixedRotation"] = comp.fixedRotation;
                c["isAwake"] = comp.isAwake;
                c["isEnabled"] = comp.isEnabled;
                entry.components.push_back(c);
            }

            // BoxCollider
            if (entity.HasComponent<BoxColliderComponent>())
            {
                const auto &comp = entity.GetComponent<BoxColliderComponent>();
                json c;
                c["type"] = "BoxCollider";
                c["displayName"] = "Box Collider";
                c["center"] = { comp.center.x, comp.center.y, comp.center.z };
                c["size"] = { comp.scale.x, comp.scale.y, comp.scale.z };
                entry.components.push_back(c);
            }

            // SphereCollider
            if (entity.HasComponent<SphereColliderComponent>())
            {
                const auto &comp = entity.GetComponent<SphereColliderComponent>();
                json c;
                c["type"] = "SphereCollider";
                c["displayName"] = "Sphere Collider";
                c["center"] = { comp.center.x, comp.center.y, comp.center.z };
                c["radius"] = comp.radius;
                entry.components.push_back(c);
            }

            // CapsuleCollider
            if (entity.HasComponent<CapsuleColliderComponent>())
            {
                const auto &comp = entity.GetComponent<CapsuleColliderComponent>();
                json c;
                c["type"] = "CapsuleCollider";
                c["displayName"] = "Capsule Collider";
                c["center"] = { comp.center.x, comp.center.y, comp.center.z };
                c["radius"] = comp.radius;
                c["height"] = comp.height;
                entry.components.push_back(c);
            }

            // MeshCollider
            if (entity.HasComponent<MeshColliderComponent>())
            {
                const auto &comp = entity.GetComponent<MeshColliderComponent>();
                json c;
                c["type"] = "MeshCollider";
                c["displayName"] = "Mesh Collider";
                c["center"] = { comp.center.x, comp.center.y, comp.center.z };
                c["convex"] = comp.convex;
                entry.components.push_back(c);
            }

            // PlaneCollider
            if (entity.HasComponent<PlaneColliderComponent>())
            {
                const auto &comp = entity.GetComponent<PlaneColliderComponent>();
                json c;
                c["type"] = "PlaneCollider";
                c["displayName"] = "Plane Collider";
                c["scale"] = { comp.scale.x, comp.scale.y, comp.scale.z };
                entry.components.push_back(c);
            }

            // PhysicsJoint
            if (entity.HasComponent<PhysicsJointComponent>())
            {
                const auto &comp = entity.GetComponent<PhysicsJointComponent>();
                json c;
                c["type"] = "PhysicsJoint";
                c["displayName"] = "Physics Joint";
                c["jointType"] = physics::JointTypeToString(comp.desc.type);
                c["connectedEntity"] = static_cast<uint64_t>(comp.connectedEntity);
                entry.components.push_back(c);
            }

            // BoxCollider2D
            if (entity.HasComponent<BoxCollider2DComponent>())
            {
                const auto &comp = entity.GetComponent<BoxCollider2DComponent>();
                json c;
                c["type"] = "BoxCollider2D";
                c["displayName"] = "Box Collider 2D";
                c["offset"] = { comp.offset.x, comp.offset.y };
                c["size"] = { comp.size.x, comp.size.y };
                c["density"] = comp.density;
                c["friction"] = comp.friction;
                c["restitution"] = comp.restitution;
                c["isSensor"] = comp.isSensor;
                entry.components.push_back(c);
            }

            // CircleCollider2D
            if (entity.HasComponent<CircleCollider2DComponent>())
            {
                const auto &comp = entity.GetComponent<CircleCollider2DComponent>();
                json c;
                c["type"] = "CircleCollider2D";
                c["displayName"] = "Circle Collider 2D";
                c["center"] = { comp.center.x, comp.center.y };
                c["radius"] = comp.radius;
                c["density"] = comp.density;
                c["friction"] = comp.friction;
                c["restitution"] = comp.restitution;
                c["isSensor"] = comp.isSensor;
                entry.components.push_back(c);
            }

            // AudioSource
            if (entity.HasComponent<AudioSourceComponent>())
            {
                const auto &comp = entity.GetComponent<AudioSourceComponent>();
                json c;
                c["type"] = "AudioSource";
                c["displayName"] = "Audio Source";
                c["volume"] = comp.volume;
                c["pitch"] = comp.pitch;
                c["pan"] = comp.pan;
                c["playOnStart"] = comp.playOnStart;
                c["loop"] = comp.loop;
                entry.components.push_back(c);
            }

            // Text
            if (entity.HasComponent<TextComponent>())
            {
                const auto &comp = entity.GetComponent<TextComponent>();
                json c;
                c["type"] = "Text";
                c["displayName"] = "Text";
                c["text"] = comp.text;
                c["color"] = { comp.color.r, comp.color.g, comp.color.b, comp.color.a };
                c["kerning"] = comp.kerning;
                c["lineSpacing"] = comp.lineSpacing;
                c["fontSize"] = comp.fontSize;
                c["screenSpace"] = comp.screenSpace;
                c["billboard"] = comp.billboard;
                c["centerAlign"] = comp.centerAlign;
                entry.components.push_back(c);
            }

            // Script
            if (entity.HasComponent<ScriptComponent>())
            {
                const auto &comp = entity.GetComponent<ScriptComponent>();
                json c;
                c["type"] = "Script";
                c["displayName"] = "Script";
                c["scriptHandle"] = static_cast<uint64_t>(comp.scriptHandle);
                c["className"] = comp.className;
                entry.components.push_back(c);
            }

            if (entity.HasComponent<LuaScriptComponent>())
            {
                const auto &comp = entity.GetComponent<LuaScriptComponent>();
                json c;
                c["type"] = "LuaScript";
                c["displayName"] = "Lua Script";
                c["scriptHandle"] = static_cast<uint64_t>(comp.scriptHandle);
                c["scriptPath"] = comp.scriptPath.generic_string();
                if (!comp.fields.empty())
                {
                    json fieldsObj = json::object();
                    for (const auto &[name, field] : comp.fields)
                    {
                        json fj;
                        fj["type"] = ScriptFieldTypeToString(field.type);
                        std::visit([&fj](const auto &v)
                        {
                            using T = std::decay_t<decltype(v)>;
                            if constexpr (std::is_same_v<T, std::monostate>)
                                fj["value"] = nullptr;
                            else if constexpr (std::is_same_v<T, glm::vec2>)
                                fj["value"] = { v.x, v.y };
                            else if constexpr (std::is_same_v<T, glm::vec3>)
                                fj["value"] = { v.x, v.y, v.z };
                            else if constexpr (std::is_same_v<T, glm::vec4>)
                                fj["value"] = { v.x, v.y, v.z, v.w };
                            else
                                fj["value"] = v;
                        }, field.value);
                        fieldsObj[name] = fj;
                    }
                    c["fields"] = fieldsObj;
                }
                entry.components.push_back(c);
            }

            // WorldEnvironment
            if (entity.HasComponent<WorldEnvironment>())
            {
                const auto &comp = entity.GetComponent<WorldEnvironment>();
                json c;
                c["type"] = "WorldEnvironment";
                c["displayName"] = "World Environment";
                c["exposure"] = comp.exposure;
                c["gamma"] = comp.gamma;
                c["ambient"] = comp.ambient;
                c["fogDensity"] = comp.fogDensity;
                c["fogColor"] = { comp.fogColor.r, comp.fogColor.g, comp.fogColor.b, comp.fogColor.a };
                c["fogStart"] = comp.fogStart;
                c["fogEnd"] = comp.fogEnd;
                entry.components.push_back(c);
            }

            // CharacterController
            if (entity.HasComponent<CharacterControllerComponent>())
            {
                const auto &comp = entity.GetComponent<CharacterControllerComponent>();
                json c;
                c["type"] = "CharacterController";
                c["displayName"] = "Character Controller";
                c["radius"] = comp.radius;
                c["height"] = comp.height;
                c["maxStepHeight"] = comp.maxStepHeight;
                c["maxSlopeAngle"] = comp.maxSlopeAngle;
                c["mass"] = comp.mass;
                c["friction"] = comp.friction;
                entry.components.push_back(c);
            }

            // Rendering
            if (entity.HasComponent<RenderingComponent>())
            {
                const auto &comp = entity.GetComponent<RenderingComponent>();
                json c;
                c["type"] = "Rendering";
                c["displayName"] = "Rendering";
                c["visible"] = comp.visible;
                c["mobility"] = static_cast<int>(comp.mobility);
                entry.components.push_back(c);
            }

            // Arrow
            if (entity.HasComponent<ArrowComponent>())
            {
                const auto &comp = entity.GetComponent<ArrowComponent>();
                json c;
                c["type"] = "Arrow";
                c["displayName"] = "Arrow";
                c["color"] = { comp.color.r, comp.color.g, comp.color.b, comp.color.a };
                c["length"] = comp.length;
                c["headSize"] = comp.headSize;
                c["editorOnly"] = comp.editorOnly;
                entry.components.push_back(c);
            }

            // Widget
            if (entity.HasComponent<WidgetComponent>())
            {
                const auto &comp = entity.GetComponent<WidgetComponent>();
                json c;
                c["type"] = "Widget";
                c["displayName"] = "Widget UI";
                c["widgetHandle"] = static_cast<uint64_t>(comp.widgetHandle);
                entry.components.push_back(c);
            }

            // Animator2D
            if (entity.HasComponent<Animator2DComponent>())
            {
                const auto &comp = entity.GetComponent<Animator2DComponent>();
                json c;
                c["type"] = "Animator2D";
                c["displayName"] = "Animator 2D";
                c["controllerHandle"] = static_cast<uint64_t>(comp.controllerHandle);
                c["currentState"] = comp.currentStateName;
                entry.components.push_back(c);
            }

            // IrradianceVolume
            if (entity.HasComponent<IrradianceVolumeComponent>())
            {
                const auto &comp = entity.GetComponent<IrradianceVolumeComponent>();
                json c;
                c["type"] = "IrradianceVolume";
                c["displayName"] = "Irradiance Volume";
                c["intensity"] = comp.intensity;
                c["dynamicRelight"] = comp.dynamicRelight;
                entry.components.push_back(c);
            }

            // ReflectionProbe
            if (entity.HasComponent<ReflectionProbeComponent>())
            {
                const auto &comp = entity.GetComponent<ReflectionProbeComponent>();
                json c;
                c["type"] = "ReflectionProbe";
                c["displayName"] = "Reflection Probe";
                c["resolution"] = comp.resolution;
                c["intensity"] = comp.intensity;
                entry.components.push_back(c);
            }

            // Terrain
            if (entity.HasComponent<TerrainComponent>())
            {
                const auto &comp = entity.GetComponent<TerrainComponent>();
                json c;
                c["type"] = "Terrain";
                c["displayName"] = "Terrain";
                c["worldSize"] = comp.worldSize;
                c["maxHeight"] = comp.maxHeight;
                entry.components.push_back(c);
            }

            // HeightFieldCollider
            if (entity.HasComponent<HeightFieldColliderComponent>())
            {
                const auto &comp = entity.GetComponent<HeightFieldColliderComponent>();
                json c;
                c["type"] = "HeightFieldCollider";
                c["displayName"] = "HeightField Collider";
                c["sampleCount"] = comp.sampleCount;
                entry.components.push_back(c);
            }

            // Prefab
            if (entity.HasComponent<PrefabComponent>())
            {
                const auto &comp = entity.GetComponent<PrefabComponent>();
                json c;
                c["type"] = "Prefab";
                c["displayName"] = "Prefab";
                c["prefabHandle"] = static_cast<uint64_t>(comp.prefabHandle);
                c["isRoot"] = comp.isRoot;
                entry.components.push_back(c);
            }

            // ParticleSystem
            if (entity.HasComponent<ParticleSystemComponent>())
            {
                const auto &comp = entity.GetComponent<ParticleSystemComponent>();
                json c;
                c["type"] = "ParticleSystem";
                c["displayName"] = "Particle System";
                c["isPlaying"] = comp.isPlaying;
                c["maxParticles"] = comp.settings.maxParticles;
                entry.components.push_back(c);
            }

            // NetworkIdentity
            if (entity.HasComponent<NetworkIdentityComponent>())
            {
                const auto &comp = entity.GetComponent<NetworkIdentityComponent>();
                json c;
                c["type"] = "NetworkIdentity";
                c["displayName"] = "Network Identity";
                c["netId"] = comp.netId;
                c["replicate"] = comp.replicate;
                entry.components.push_back(c);
            }

            // AudioListener
            if (entity.HasComponent<AudioListenerComponent>())
            {
                const auto &comp = entity.GetComponent<AudioListenerComponent>();
                json c;
                c["type"] = "AudioListener";
                c["displayName"] = "Audio Listener";
                c["enabled"] = comp.enabled;
                c["primary"] = comp.primary;
                entry.components.push_back(c);
            }

            // Vehicle
            if (entity.HasComponent<VehicleComponent>())
            {
                const auto &comp = entity.GetComponent<VehicleComponent>();
                json c;
                c["type"] = "Vehicle";
                c["displayName"] = "Vehicle";
                c["enabled"] = comp.enabled;
                c["wheelCount"] = comp.desc.wheels.size();
                entry.components.push_back(c);
            }

            // Ragdoll
            if (entity.HasComponent<RagdollComponent>())
            {
                const auto &comp = entity.GetComponent<RagdollComponent>();
                json c;
                c["type"] = "Ragdoll";
                c["displayName"] = "Ragdoll";
                c["active"] = comp.active;
                c["boneCount"] = comp.boneConfigs.size();
                entry.components.push_back(c);
            }

            // NavMesh
            if (entity.HasComponent<NavMeshComponent>())
            {
                const auto &comp = entity.GetComponent<NavMeshComponent>();
                json c;
                c["type"] = "NavMesh";
                c["displayName"] = "NavMesh";
                c["isBuilt"] = comp.navMesh && comp.navMesh->IsBuilt();
                c["nodeCount"] = comp.navMesh ? comp.navMesh->GetNodeCount() : 0;
                c["layerMask"] = comp.settings.layerMask;
                c["staticOnly"] = comp.settings.staticOnly;
                c["skipSensors"] = comp.settings.skipSensors;
                c["includeWithoutRigidbody"] = comp.settings.includeWithoutRigidbody;
                entry.components.push_back(c);
            }

            // NavAgent
            if (entity.HasComponent<NavAgentComponent>())
            {
                const auto &comp = entity.GetComponent<NavAgentComponent>();
                json c;
                c["type"] = "NavAgent";
                c["displayName"] = "NavAgent";
                c["radius"] = comp.radius;
                c["maxSpeed"] = comp.maxSpeed;
                entry.components.push_back(c);
            }

            // BehaviorTree
            if (entity.HasComponent<BehaviorTreeComponent>())
            {
                const auto &comp = entity.GetComponent<BehaviorTreeComponent>();
                json c;
                c["type"] = "BehaviorTree";
                c["displayName"] = "Behavior Tree";
                c["enabled"] = comp.enabled;
                c["treeName"] = comp.treeName;
                entry.components.push_back(c);
            }

            // Decal
            if (entity.HasComponent<DecalComponent>())
            {
                const auto &comp = entity.GetComponent<DecalComponent>();
                json c;
                c["type"] = "Decal";
                c["displayName"] = "Decal";
                c["visible"] = comp.visible;
                c["opacity"] = comp.opacity;
                c["sortPriority"] = comp.sortPriority;
                c["lifetime"] = comp.lifetime;
                c["fadeOutDuration"] = comp.fadeOutDuration;
                entry.components.push_back(c);
            }

            if (entity.HasComponent<VfxEffectComponent>())
            {
                const auto &comp = entity.GetComponent<VfxEffectComponent>();
                json c;
                c["type"] = "VfxEffect";
                c["displayName"] = "VFX Effect";
                c["effectHandle"] = static_cast<uint64_t>(comp.effectHandle);
                c["playOnStart"] = comp.playOnStart;
                c["loop"] = comp.loop;
                c["speed"] = comp.speed;
                c["scale"] = comp.scale;
                entry.components.push_back(c);
            }

            if (entity.HasComponent<TrailRendererComponent>())
            {
                const auto &comp = entity.GetComponent<TrailRendererComponent>();
                json c;
                c["type"] = "TrailRenderer";
                c["displayName"] = "Trail Renderer";
                c["emitting"] = comp.emitting;
                c["lifetime"] = comp.lifetime;
                c["startWidth"] = comp.startWidth;
                c["endWidth"] = comp.endWidth;
                entry.components.push_back(c);
            }

            if (entity.HasComponent<AudioReverbZoneComponent>())
            {
                const auto &comp = entity.GetComponent<AudioReverbZoneComponent>();
                json c;
                c["type"] = "AudioReverbZone";
                c["displayName"] = "Audio Reverb Zone";
                c["enabled"] = comp.enabled;
                c["minDistance"] = comp.minDistance;
                c["maxDistance"] = comp.maxDistance;
                entry.components.push_back(c);
            }

            if (entity.HasComponent<SaveableEntityComponent>())
            {
                const auto &comp = entity.GetComponent<SaveableEntityComponent>();
                json c;
                c["type"] = "SaveableEntity";
                c["displayName"] = "Saveable Entity";
                c["saveKey"] = comp.saveKey;
                c["saveTransform"] = comp.saveTransform;
                entry.components.push_back(c);
            }

            if (entity.HasComponent<StreamingVolumeComponent>())
            {
                const auto &comp = entity.GetComponent<StreamingVolumeComponent>();
                json c;
                c["type"] = "StreamingVolume";
                c["displayName"] = "Streaming Volume";
                c["targetCellId"] = static_cast<uint64_t>(comp.targetCellId);
                c["triggerRadius"] = comp.triggerRadius;
                entry.components.push_back(c);
            }

            entries[entry.id] = std::move(entry);
            allIdsInOrder.push_back(entry.id);
        }

        // Build parent-child tree preserving scene->rootEntityOrder and IDComponent::children order.
        std::unordered_set<uint64_t> seenRoots;
        seenRoots.reserve(entries.size());
        for (const UUID &rootUuid : scene->rootEntityOrder)
        {
            const uint64_t raw = static_cast<uint64_t>(rootUuid);
            auto it = entries.find(raw);
            if (it != entries.end()
                && (it->second.parent == 0 || entries.find(it->second.parent) == entries.end())
                && seenRoots.insert(raw).second)
            {
                rootIds.push_back(raw);
            }
        }
        for (uint64_t id : allIdsInOrder)
        {
            const auto &entry = entries[id];
            if ((entry.parent == 0 || entries.find(entry.parent) == entries.end())
                && seenRoots.insert(id).second)
            {
                rootIds.push_back(id);
            }
        }

        std::unordered_map<uint64_t, std::unordered_set<uint64_t>> seenChildrenByParent;
        for (auto &[parentId, parentEntry] : entries)
        {
            auto &seenChildren = seenChildrenByParent[parentId];
            for (uint64_t childId : parentEntry.declaredChildren)
            {
                auto it = entries.find(childId);
                if (it != entries.end()
                    && it->second.parent == parentId
                    && seenChildren.insert(childId).second)
                {
                    parentEntry.childIds.push_back(childId);
                }
            }
        }
        for (uint64_t id : allIdsInOrder)
        {
            const auto &entry = entries[id];
            if (entry.parent != 0 && entries.find(entry.parent) != entries.end())
            {
                auto &seenChildren = seenChildrenByParent[entry.parent];
                if (seenChildren.insert(id).second)
                {
                    entries[entry.parent].childIds.push_back(id);
                }
            }
        }

        std::function<json(uint64_t)> buildNode = [&](uint64_t id) -> json
            {
                const auto &e = entries[id];
                json node;
                node["id"] = std::to_string(e.id);
                node["rawId"] = e.id;
                node["name"] = e.name;
                if (e.parent != 0)
                    node["parentId"] = std::to_string(e.parent);
                else
                    node["parentId"] = nullptr;
                node["isActive"] = e.isActive;
                node["components"] = e.components;

                json children = json::array();
                for (uint64_t childId : e.childIds)
                {
                    children.push_back(buildNode(childId));
                }
                node["children"] = children;
                return node;
            };

        json rootArray = json::array();
        for (uint64_t id : rootIds)
        {
            rootArray.push_back(buildNode(id));
        }

        return rootArray.dump();
    }
}
