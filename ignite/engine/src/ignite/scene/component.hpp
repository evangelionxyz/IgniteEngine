// Copyright (c) 2026 Evangelion Manuhutu

#pragma once
#ifndef IGN_COMPONENT_HPP
#define IGN_COMPONENT_HPP

#ifdef uuid
#undef uuid
#endif

#include "icomponent.hpp"
#include "ignite/terrain/terrain.hpp"
#include "ignite/animation/skeletal_animation.hpp"
#include "ignite/animation/skeleton.hpp"
#include "ignite/animation/animation_2d.hpp"
#include "ignite/animation/animator/animator.hpp"
#include "ignite/animation/animator/animator_controller_2d.hpp"
#include "ignite/animation/ik_solver.hpp"
#include "ignite/animation/ragdoll_system.hpp"
#include "ignite/ai/nav_mesh.hpp"
#include "ignite/ai/nav_crowd.hpp"
#include "ignite/ai/behavior_tree.hpp"
#include "ignite/ai/ai_perception.hpp"
#include "ignite/core/uuid.hpp"
#include "ignite/graphics/objects/material.hpp"
#include "ignite/graphics/objects/material_2d.hpp"
#include "ignite/graphics/objects/mesh.hpp"
#include "ignite/graphics/objects/environment.hpp"
#include "ignite/graphics/objects/procedural_sky.hpp"
#include "ignite/graphics/objects/particle_system.hpp"
#include "ignite/graphics/gpu_data.hpp"
#include "ignite/math/aabb.hpp"
#include "ignite/math/transform.hpp"
#include "scene_camera.hpp"
#include "ignite/core/string_utils.hpp"
#include "ignite/physics/3d/physics_3d.hpp"
#include "ignite/scripting/lua/lua_field.hpp"

#include <string>
#include <unordered_map>
#include <glm/glm.hpp>
#include <filesystem>

// Forward declaration
namespace JPH
{
    class Body;
    class CharacterVirtual;
}

namespace ignite
{
    class Texture;
    class Skeleton;
    class AnimatorController;
    class ConstantBuffer;
    class ScriptInstance;

    static std::unordered_map<std::string, CompType> s_ComponentsName =
    {
        { "Camera", CompType_Camera },
        { "Arrow", CompType_Arrow },
        { "Rendering", CompType_Rendering },
        { "Rigid Body 2D", CompType_Rigidbody2D },
        { "Directional Light", CompType_DirectionalLight },
        { "Box Collider 2D", CompType_BoxCollider2D },
        { "Circle Collider 2D", CompType_CircleCollider2D },
        { "Sprite 2D", CompType_Sprite2D },
        { "Circle 2D", CompType_Circle2D },
        { "Point Light 2D", CompType_PointLight2D },
        { "Text", CompType_Text },
        { "SkeletalMesh", CompType_SkeletalMesh },
        { "StaticMesh", CompType_StaticMesh },
        { "Rigid Body", CompType_Rigidbody },
        { "Box Collider", CompType_BoxCollider },
        { "Widget", CompType_Widget },
        { "Sphere Collider", CompType_SphereCollider },
        { "Capsule Collider", CompType_CapsuleCollider },
        { "Network Identity", CompType_NetworkIdentity },
        { "Mesh Collider", CompType_MeshCollider },
        { "Plane Collider", CompType_PlaneCollider },
        { "Audio Source", CompType_AudioSource },
        { "Audio Listener", CompType_AudioListener },
        { "World Environment", CompType_WorldEnvironment },
        { "C# Script", CompType_Script },
        { "Lua Script", CompType_LuaScript },
        { "Animator 2D", CompType_Animator2D },
        { "Point Light", CompType_PointLight },
        { "Spot Light", CompType_SpotLight },
        { "Character Controller", CompType_CharacterController },
        { "Terrain", CompType_Terrain },
        { "HeightField Collider", CompType_HeightFieldCollider },
        { "Prefab", CompType_Prefab },
        { "Particle System", CompType_ParticleSystem },
        { "Joint", CompType_PhysicsJoint },
        { "Irradiance Volume", CompType_IrradianceVolume },
        { "Reflection Probe", CompType_ReflectionProbe },
        { "Vehicle", CompType_Vehicle },
        { "Ragdoll", CompType_Ragdoll },
        { "NavMesh", CompType_NavMesh },
        { "Nav Agent", CompType_NavAgent },
        { "Behavior Tree", CompType_BehaviorTree },
        { "Decal", CompType_Decal },
        { "Virtual Camera", CompType_VirtualCamera },
        { "Spring Arm", CompType_SpringArm },
        { "Time Dilation", CompType_TimeDilation },
        { "Gameplay Tag", CompType_GameplayTag },
        { "VFX Effect", CompType_VfxEffect },
        { "Trail Renderer", CompType_TrailRenderer },
        { "Audio Reverb Zone", CompType_AudioReverbZone },
        { "Saveable Entity", CompType_SaveableEntity },
        { "Streaming Volume", CompType_StreamingVolume },
    };

    enum EntityType : uint16_t
    {
        EntityType_Node = BIT(0),
        EntityType_Camera = BIT(1),
        EntityType_Mesh = BIT(2),
        EntityType_Prefab = BIT(3),
        EntityType_Joint = BIT(4),
        EntityType_Audio = BIT(5),
        EntityType_Invalid = BIT(6),
        EntityType_Folder = BIT(7),
        EntityType_WorldEnvironment = BIT(8)
    };

    // --- 1.  Tiny helpers so the enum behaves like a bit-mask ------------------
    constexpr EntityType operator|(EntityType a, EntityType b)
    {
        return static_cast<EntityType>(static_cast<uint16_t>(a) | static_cast<uint16_t>(b));
    }

    constexpr EntityType operator&(EntityType a, EntityType b)
    {
        return static_cast<EntityType>(static_cast<uint16_t>(a) & static_cast<uint16_t>(b));
    }

    // --- 2.  Lookup table: bit value  -> literal string ------------------------
    static constexpr std::array<std::pair<EntityType, const char *>, 9> kEntityNames{ {
        {EntityType_Node            , "Node"},
        {EntityType_Camera          , "Camera"},
        {EntityType_Mesh            , "Mesh"},
        {EntityType_Prefab          , "Prefab"},
        {EntityType_Joint           , "Joint"},
        {EntityType_Audio           , "Audio"},
        {EntityType_Invalid         , "Invalid"},
        {EntityType_Folder          , "Folder"},
        {EntityType_WorldEnvironment, "WorldEnvironment"}
    } };

    // --- 3.  Convert an OR-combination of flags to a pipe-separated string ------
    inline std::string EntityTypeFlagsToString(EntityType flags)
    {
        std::ostringstream oss;
        bool first = true;

        for (auto [bit, name] : kEntityNames)
        {
            if ((flags & bit) != static_cast<EntityType>(0))
            {
                if (!first) oss << " | ";
                oss << name;
                first = false;
            }
        }

        if (first) // nothing matched → treat as “Invalid”
            oss << "Invalid";

        return oss.str();
    }

    static EntityType EntityTypeFromStringFlags(const std::string &typeStr)
    {
        static const std::unordered_map<std::string, EntityType> stringToType = {
            {"Node", EntityType_Node},
            {"Camera", EntityType_Camera},
            {"Mesh", EntityType_Mesh},
            {"Prefab", EntityType_Prefab},
            {"Joint", EntityType_Joint},
            {"Audio", EntityType_Audio},
            {"WorldEnvironment", EntityType_WorldEnvironment},
            {"Invalid", EntityType_Invalid},
            {"Folder", EntityType_Folder}
        };

        EntityType result = static_cast<EntityType>(0);
        std::istringstream stream(typeStr);
        std::string token;

        while (std::getline(stream, token, '|'))
        {
            std::string trimmed = stringutils::Trim(token);
            auto it = stringToType.find(trimmed);
            if (it != stringToType.end())
            {
                result = static_cast<EntityType>(result | it->second);
            }
        }

        return result == static_cast<EntityType>(0) ? EntityType_Invalid : result;
    }

    static const char *ComponentTypeToString(const CompType type)
    {
        switch (type)
        {
            case CompType_Camera: return "CompType_Camera";
            case CompType_Arrow: return "CompType_Arrow";
            case CompType_Rendering: return "CompType_Rendering";
            case CompType_Rigidbody2D: return "CompType_Rigidbody2D";
            case CompType_BoxCollider2D: return "CompType_BoxCollider2D";
            case CompType_CircleCollider2D: return "CompType_CircleCollider2D";
            case CompType_DirectionalLight: return "CompType_DirectionalLight";
            case CompType_Sprite2D: return "CompType_Sprite2D";
            case CompType_Circle2D: return "CompType_Circle2D";
            case CompType_PointLight2D: return "CompType_PointLight2D";
            case CompType_SkeletalMesh: return "CompType_SkeletalMesh";
            case CompType_StaticMesh: return "CompType_StaticMesh";
            case CompType_Rigidbody: return "CompType_Rigidbody";
            case CompType_PlaneCollider: return "CompType_PlaneCollider";
            case CompType_BoxCollider: return "CompType_BoxCollider";
            case CompType_SphereCollider: return "CompType_SphereCollider";
            case CompType_CapsuleCollider: return "CompType_CapsuleCollider";
            case CompType_MeshCollider: return "CompType_MeshCollider";
            case CompType_AudioSource: return "CompType_AudioSource";
            case CompType_Text: return "CompType_Text";
            case CompType_Script: return "CompType_Script";
            case CompType_LuaScript: return "CompType_LuaScript";
            case CompType_WorldEnvironment: return "CompType_WorldEnvironment";
            case CompType_Animator2D: return "CompType_Animator2D";
            case CompType_HeightFieldCollider: return "CompType_HeightFieldCollider";
            case CompType_NetworkIdentity: return "CompType_NetworkIdentity";
            case CompType_ID: return "CompType_ID";
            case CompType_Transform: return "CompType_Transform";
            case CompType_Widget: return "CompType_Widget";
            case CompType_PointLight: return "CompType_PointLight";
            case CompType_SpotLight: return "CompType_SpotLight";
            case CompType_CharacterController: return "CompType_CharacterController";
            case CompType_Terrain: return "CompType_Terrain";
            case CompType_Prefab: return "CompType_Prefab";
            case CompType_ParticleSystem: return "CompType_ParticleSystem";
            case CompType_PhysicsJoint: return "CompType_PhysicsJoint";
            case CompType_IrradianceVolume: return "CompType_IrradianceVolume";
            case CompType_ReflectionProbe: return "CompType_ReflectionProbe";
            case CompType_AudioListener: return "CompType_AudioListener";
            case CompType_Vehicle: return "CompType_Vehicle";
            case CompType_Ragdoll: return "CompType_Ragdoll";
            case CompType_NavMesh: return "CompType_NavMesh";
            case CompType_NavAgent: return "CompType_NavAgent";
            case CompType_BehaviorTree: return "CompType_BehaviorTree";
            case CompType_Decal: return "CompType_Decal";
            case CompType_VirtualCamera: return "CompType_VirtualCamera";
            case CompType_SpringArm: return "CompType_SpringArm";
            case CompType_TimeDilation: return "CompType_TimeDilation";
            case CompType_GameplayTag: return "CompType_GameplayTag";
            case CompType_VfxEffect: return "CompType_VfxEffect";
            case CompType_TrailRenderer: return "CompType_TrailRenderer";
            case CompType_AudioReverbZone: return "CompType_AudioReverbZone";
            case CompType_SaveableEntity: return "CompType_SaveableEntity";
            case CompType_StreamingVolume: return "CompType_StreamingVolume";
            case CompType_Invalid:
            default: return "Invalid Component";
        }
    }

#ifdef uuid
#undef uuid
#endif
    class IDComponent final : public IComponent
    {
    public:
        std::string name;
        UUID uuid;
        UUID parent = UUID(0);
        std::vector<UUID> children;
        EntityType type;

        void AddChild(UUID childId)
        {
            children.push_back(childId);
        }

        void RemoveChild(UUID childId)
        {
            std::erase_if(children, [childId](const UUID id)
            {
                return id == childId;
            });
        }

        bool HasChild() const
        {
            return !children.empty();
        }

        bool IsInType(EntityType type) const
        {
            return (this->type & type) != 0;
        }

        IDComponent(const std::string &_name,  EntityType _type, const UUID &_uuid = UUID())
            : name(_name)
            , type(_type)
            , uuid(_uuid)
        {
        }

        COMPONENT_CLASS_TYPE(CompType_ID)
    };

    class CameraComponent : public IComponent
    {
    public:
        SceneCamera camera;
        bool primary = true;

        CameraComponent() = default;

        COMPONENT_CLASS_TYPE(CompType_Camera)
    };

    class ArrowComponent : public IComponent
    {
    public:
        glm::vec4 color = { 1.0f, 0.35f, 0.15f, 1.0f };
        float length = 1.5f;
        float headSize = 0.25f;
        bool editorOnly = true;

        ArrowComponent() = default;
        COMPONENT_CLASS_TYPE(CompType_Arrow)
    };

    class TransformComponent : public IComponent
    {
    public:
        Transform world;
        Transform local;

        // ==== RUNTIME DATA ====
        glm::mat4 cachedWorldMatrix = glm::mat4(1.0f);
        glm::vec3 lastLocalTranslation = glm::vec3(0.0f);
        glm::quat lastLocalRotation = glm::quat(1.0f, 0.0f, 0.0f, 0.0f);
        glm::vec3 lastLocalScale = glm::vec3(1.0f);
        uint64_t worldVersion = 0;
        bool hasCachedWorld = false;

        TransformComponent() = default;

        COMPONENT_CLASS_TYPE(CompType_Transform)
    };

    enum class EntityMobility : int
    {
        Static = 0,
        Movable = 1,
    };

    class RenderingComponent : public IComponent
    {
    public:
        bool visible = true;
        EntityMobility mobility = EntityMobility::Static;
        bool castShadow = true;
        bool receiveShadow = true;
        bool contributeGI = true;
        bool receiveGI = true;
        float cameraDitherOpacity = 1.0f; // Driven by SpringArmComponent proximity dither (runtime)

        bool IsStaticForGI() const { return mobility == EntityMobility::Static && contributeGI; }

        RenderingComponent() = default;

        COMPONENT_CLASS_TYPE(CompType_Rendering)
    };

    class DirectionalLightComponent : public IComponent
    {
    public:
        DirectionalLightComponent() = default;

        glm::vec4 color = { 1.0f, 1.0f, 1.0f, 1.0f };
        float intensity = 3.0f;
        float angularRadius = 45.0f; // degrees

        // Shadow
        float shadowStrength = 1.0f;
        float shadowMinBias = 0.0002f;
        float shadowMaxBias = 0.002f;
        float pcfRadius = 1.5f;
        float shadowDistance = 200.0f; // max distance (world units) from camera at which shadows are rendered
        int shadowResolution = 2; // 0=Low, 1=Medium, 2=High, 3=Ultra
        bool cascadeShadow = true;
        bool softShadows = true;
        bool bakeIndirect = true;

        COMPONENT_CLASS_TYPE(CompType_DirectionalLight)
    };

    class PointLightComponent : public IComponent
    {
    public:
        PointLightComponent() = default;

        glm::vec4 color = { 1.0f, 1.0f, 1.0f, 1.0f };
        float intensity = 1.0f;
        float range = 10.0f;
        bool enabled = true;
        bool bakeIndirect = true;

        // Attenuation: 1 / (constant + linear*d + quadratic*d^2)
        float constantAttenuation = 1.0f;
        float linearAttenuation = 0.09f;
        float quadraticAttenuation = 0.032f;

        // Shadows
        bool castShadow = true;
        bool bakeStaticShadow = true;
        bool softShadows = true;
        float shadowStrength = 1.0f;
        float shadowBias = 0.015f;
        float pcfRadius = 0.02f;

        COMPONENT_CLASS_TYPE(CompType_PointLight)
    };

    class SpotLightComponent : public IComponent
    {
    public:
        SpotLightComponent() = default;

        glm::vec4 color = { 1.0f, 1.0f, 1.0f, 1.0f };
        float intensity = 1.0f;
        float range = 10.0f;
        bool enabled = true;
        bool bakeIndirect = true;

        // Attenuation: 1 / (constant + linear*d + quadratic*d^2)
        float constantAttenuation = 1.0f;
        float linearAttenuation = 0.09f;
        float quadraticAttenuation = 0.032f;

        // Cone angles in degrees
        float innerConeAngle = 12.5f;  // Full-intensity inner cone
        float outerConeAngle = 45.0f;  // Falloff outer cone

        // Shadows
        bool castShadow = true;
        bool bakeStaticShadow = true;
        bool softShadows = true;
        float shadowStrength = 1.0f;
        float shadowBias = 0.015f;
        float pcfRadius = 0.02f;

        COMPONENT_CLASS_TYPE(CompType_SpotLight)
    };

    class WorldEnvironment : public IComponent
    {
    public:
        Ref<Environment> environment;
        AssetHandle hdrHandle = AssetHandle(0);

        SkyType skyType = SkyType::HDRI;
        AtmosphereParams atmosphereParams;

        float exposure = 1.0f;
        float gamma = 2.2f;
        float ambient = 0.5f;
        bool enableIBL = true;

        // Fog
        float fogDensity = 0.0f;
        glm::vec4 fogColor = glm::vec4(0.5f, 0.6f, 0.7f, 1.0f);
        float fogStart = 10.0f;
        float fogEnd = 100.0f;

        // Volumetric Fog & Light Shafts (Froxel 3D)
        struct VolumetricFogSettings
        {
            bool enabled = false;
            float density = 0.02f;
            float scattering = 0.75f;
            float absorption = 0.15f;
            float anisotropy = 0.55f;       // Henyey-Greenstein g in [-0.9, 0.9]
            float heightFalloff = 0.15f;
            float heightOffset = 0.0f;
            float maxDistance = 120.0f;
            float lightShaftIntensity = 1.0f;
            float temporalBlend = 0.85f;
            glm::vec3 albedo = glm::vec3(0.85f, 0.90f, 1.0f);
        };
        VolumetricFogSettings volumetricFog;

        struct VolumetricCloudSettings
        {
            bool enabled = false;
            float coverage = 0.52f;
            float density = 0.045f;
            float cloudBottomAltitude = 180.0f;
            float cloudTopAltitude = 520.0f;
            float scale = 0.0012f;
            float detailScale = 0.0065f;
            float windSpeed = 8.0f;
            glm::vec2 windDirection = glm::vec2(1.0f, 0.25f);
            float silverLiningIntensity = 1.4f;
            float ambientIntensity = 0.35f;
            glm::vec3 cloudColor = glm::vec3(1.0f, 0.98f, 0.95f);
            float maxDistance = 12000.0f;
            float temporalBlend = 0.80f;
        };
        VolumetricCloudSettings volumetricClouds;

        bool gpuInitialized = false;
        bool dirtyEnvironment = true;

        COMPONENT_CLASS_TYPE(CompType_WorldEnvironment)
    };

    class IrradianceVolumeComponent : public IComponent
    {
    public:
        glm::vec3 extents = glm::vec3(10.0f);
        float spacing = 1.5f;
        int bounces = 3;
        int captureResolution = 32;
        int shOrder = 2;
        int runtimeMode = 2; // 0 = Off, 1 = Fast, 2 = LeakResistant
        bool skyVisibilitySplit = false; // M8 §3.7 separate dynamic sky visibility term
        float normalBias = 0.25f;
        float viewBias = 0.1f;
        float edgeFade = 1.0f;
        float intensity = 1.0f;
        int priority = 0;

        // Real-Time GI (DDGI-style time-sliced GPU probe relighting)
        bool dynamicRelight = false;
        uint32_t relightProbesPerFrame = 4;
        float relightHysteresis = 0.92f;
        uint32_t runtimeRelightCursor = 0;

        AssetHandle bakedAsset = AssetHandle(0);
        std::string bakedAssetPath;
        uint64_t bakeHash = 0;

        IrradianceVolumeComponent() = default;

        COMPONENT_CLASS_TYPE(CompType_IrradianceVolume)
    };

    class ReflectionProbeComponent : public IComponent
    {
    public:
        glm::vec3 influenceExtents = glm::vec3(5.0f, 3.0f, 5.0f);
        glm::vec3 projectionExtents = glm::vec3(5.0f, 3.0f, 5.0f);
        glm::vec3 captureOffset = glm::vec3(0.0f);
        float blendDistance = 1.0f;
        int resolution = 128;
        int priority = 0;
        float intensity = 1.0f;
        bool normalize = true;
        float normalizationStrength = 1.0f;
        bool boxProjection = true;
        float excludeRadius = 0.65f;

        AssetHandle bakedAsset = AssetHandle(0);
        std::string bakedAssetPath;
        uint64_t bakeHash = 0;

        ReflectionProbeComponent() = default;

        COMPONENT_CLASS_TYPE(CompType_ReflectionProbe)
    };

    class Sprite2DComponent : public IComponent
    {
    public:
        AssetHandle handle         = AssetHandle(0); // Texture handle
        AssetHandle materialHandle = AssetHandle(0); // Material2D handle

        glm::vec4 color = {1.0f, 1.0f, 1.0f, 1.0f};
        glm::vec2 tilingFactor = { 1.0f, 1.0f };

        glm::vec2 uv0 = { 0.0f, 1.0f };
        glm::vec2 uv1 = { 1.0f, 0.0f };

        bool flipY = false;
        bool flipX = false;

        COMPONENT_CLASS_TYPE(CompType_Sprite2D)
    };

    class PointLight2DComponent : public IComponent
    {
    public:
        glm::vec4 color = { 1.0f, 1.0f, 1.0f, 1.0f };
        float radius = 5.0f;
        float intensity = 1.0f;
        bool enabled = true;

        COMPONENT_CLASS_TYPE(CompType_PointLight2D)
    };

    class Circle2DComponent : public IComponent
    {
    public:
        glm::vec4 color = { 1.0f, 1.0f, 1.0f, 1.0f };
        float thickness = 1.0f;
        float fade = 0.005f;

        COMPONENT_CLASS_TYPE(CompType_Circle2D)
    };

    class TextComponent : public IComponent
    {
    public:
        AssetHandle fontHandle = AssetHandle(0);
        AssetHandle material2dHandle = AssetHandle(0);

        std::string text = "Empty";

        glm::vec4 color = glm::vec4(1.0f);
        float kerning = 0.0f;
        float lineSpacing = -0.025f;
        float fontSize = 24.0f; // pixel size when screenSpace is true
        bool screenSpace = false;
        bool billboard = false;
        bool centerAlign = false;

        TextComponent() = default;

        COMPONENT_CLASS_TYPE(CompType_Text)
    };

    class WidgetComponent : public IComponent
    {
    public:
        AssetHandle widgetHandle = AssetHandle(0);

        WidgetComponent() = default;
        COMPONENT_CLASS_TYPE(CompType_Widget)
    };

    class StaticMeshComponent : public IComponent
    {
    public:
        AssetHandle handle = AssetHandle(0);                    // class Mesh in mesh.hpp
        std::vector<AssetHandle> materialOverrides;           // per-entity per-submesh material overrides (AssetHandle(0) = use mesh default)
        int32_t forcedLOD = -1;                                 // -1 = Auto by screen size, >= 0 = force LOD level
        float lodBias = 0.0f;                                   // per-component LOD bias
        glm::mat4 normalMatrix = glm::mat4(1.0f);
        AABB worldAABB;

        // ==== RUNTIME DATA ====
        std::vector<Mesh_GPUData> cachedInstanceTransforms; // cached transforms per sub-mesh instance
        uint64_t cachedWorldVersion = 0;
        AssetHandle cachedMeshHandle = AssetHandle(0);
        bool hasCachedBounds = false;

        AssetHandle GetMaterialOverride(size_t submeshIndex) const
        {
            return (submeshIndex < materialOverrides.size()) ? materialOverrides[submeshIndex] : AssetHandle(0);
        }

        void SetMaterialOverride(size_t submeshIndex, AssetHandle matHandle)
        {
            if (submeshIndex >= materialOverrides.size())
            {
                materialOverrides.resize(submeshIndex + 1, AssetHandle(0));
            }
            materialOverrides[submeshIndex] = matHandle;
        }

        void ClearMaterialOverride(size_t submeshIndex)
        {
            if (submeshIndex < materialOverrides.size())
            {
                materialOverrides[submeshIndex] = AssetHandle(0);
            }
        }

        AssetHandle ResolveMaterialHandle(size_t submeshIndex, AssetHandle fallbackHandle) const
        {
            const AssetHandle overrideHandle = GetMaterialOverride(submeshIndex);
            return (overrideHandle != AssetHandle(0)) ? overrideHandle : fallbackHandle;
        }

        StaticMeshComponent() = default;
        COMPONENT_CLASS_TYPE(CompType_StaticMesh)
    };

    class SkeletalMeshComponent : public IComponent
    {
    public:
        AssetHandle handle = AssetHandle(0);                    // class SkeletalMesh in mesh.hpp
        std::vector<AssetHandle> materialOverrides;           // per-entity per-submesh material overrides (AssetHandle(0) = use mesh default)
        int32_t forcedLOD = -1;                                 // -1 = Auto by screen size, >= 0 = force LOD level
        float lodBias = 0.0f;                                   // per-component LOD bias

        glm::mat4 normalMatrix = glm::mat4(1.0f);
        AABB worldAABB;

        // ==== RUNTIME DATA ====
        std::string currentStateName;
        float stateElapsed = 0.0f;
        float stateNormalized = 0.0f;
        bool isTransitioning = false;
        std::string transitionTargetState;
        float transitionDuration = 0.0f;
        float transitionElapsed = 0.0f;
        glm::vec2 blendSpaceSmoothedInput = glm::vec2(0.0f);
        glm::vec2 blendSpaceVelocity = glm::vec2(0.0f);
        AssetHandle runtimeAnimatorHandle = AssetHandle(0);
        std::unordered_map<std::string, AnimParam> runtimeParams;
        Ref<AnimatorController> runtimeAnimatorInstance = nullptr; // runtime-only for unique animator mode
        std::vector<glm::mat4> finalBoneTransforms; // per-entity GPU-ready bone transforms
        std::vector<Mesh_GPUData> cachedInstanceTransforms; // cached transforms per sub-mesh instance

        // ==== Socket System ====
        // Cache of animated joint transforms in model space (before inverse bind pose multiplication)
        std::vector<glm::mat4> globalJointTransforms;

        // Mapping from socket name to attached Mesh asset handle
        std::unordered_map<std::string, AssetHandle> socketAttachments;

        // Enable unique for each entity
        bool uniqueAnimator = true;

        AssetHandle GetMaterialOverride(size_t submeshIndex) const
        {
            return (submeshIndex < materialOverrides.size()) ? materialOverrides[submeshIndex] : AssetHandle(0);
        }

        void SetMaterialOverride(size_t submeshIndex, AssetHandle matHandle)
        {
            if (submeshIndex >= materialOverrides.size())
            {
                materialOverrides.resize(submeshIndex + 1, AssetHandle(0));
            }
            materialOverrides[submeshIndex] = matHandle;
        }

        void ClearMaterialOverride(size_t submeshIndex)
        {
            if (submeshIndex < materialOverrides.size())
            {
                materialOverrides[submeshIndex] = AssetHandle(0);
            }
        }

        AssetHandle ResolveMaterialHandle(size_t submeshIndex, AssetHandle fallbackHandle) const
        {
            const AssetHandle overrideHandle = GetMaterialOverride(submeshIndex);
            return (overrideHandle != AssetHandle(0)) ? overrideHandle : fallbackHandle;
        }

        void ResetAnimatorRuntime()
        {
			// Reset runtime
			this->currentStateName.clear();
			this->stateElapsed = 0.0f;
			this->stateNormalized = 0.0f;
			this->isTransitioning = false;
			this->transitionTargetState.clear();
			this->transitionDuration = 0.0f;
			this->transitionElapsed = 0.0f;
			this->blendSpaceSmoothedInput = glm::vec2(0.0f);
			this->blendSpaceVelocity = glm::vec2(0.0f);
			this->activeNotifyStates.clear();
        }

        glm::mat4 GetSocketWorldTransform(const glm::mat4 &meshWorldMatrix, const Skeleton &skeleton, const std::string &socketName) const
        {
            const auto it = skeleton.socketNameToIndex.find(socketName);
            if (it == skeleton.socketNameToIndex.end())
                return meshWorldMatrix;

            const int32_t socketIndex = it->second;
            if (socketIndex < 0 || socketIndex >= static_cast<int32_t>(skeleton.sockets.size()))
                return meshWorldMatrix;

            const JointSocket &socket = skeleton.sockets[socketIndex];
            glm::mat4 socketLocal = socket.local.GetMatrix();

            // If active bone global transforms exist from animation update, use them
            if (socket.parentJointId >= 0 && socket.parentJointId < static_cast<int32_t>(this->globalJointTransforms.size()))
            {
                return meshWorldMatrix * this->globalJointTransforms[socket.parentJointId] * socketLocal;
            }

            // Fallback: use default bind pose global transforms from skeleton
            if (socket.parentJointId >= 0 && socket.parentJointId < static_cast<int32_t>(skeleton.joints.size()))
            {
                return meshWorldMatrix * skeleton.joints[socket.parentJointId].globalTransform * socketLocal;
            }

            return meshWorldMatrix * socketLocal;
        }

        FootIKConfig footIK;
        LookAtIKConfig lookAtIK;
        RuntimeIKState runtimeIKState;
        bool usePhysicsRootMotion = true;

        // Persistent runtime montage & layer state synced with AnimatorControllerRuntime each frame
        AssetHandle activeMontageHandle = AssetHandle(0);
        float montageElapsed = 0.0f;
        float montageBlendIn = 0.12f;
        float montageBlendOut = 0.15f;
        float montageWeight = 1.0f;
        bool montageLoop = false;
        std::vector<float> layerElapsedTimes;
        std::vector<std::string> triggeredMontageNotifies;
        std::unordered_map<std::string, ActiveAnimNotifyState> activeNotifyStates;

        void PlayMontage(AssetHandle montageHandle, float blendIn = 0.12f, float blendOut = 0.15f, float weight = 1.0f, bool loop = false)
        {
            activeMontageHandle = montageHandle;
            montageElapsed = 0.0f;
            montageBlendIn = blendIn;
            montageBlendOut = blendOut;
            montageWeight = weight;
            montageLoop = loop;
            triggeredMontageNotifies.clear();
        }

        void StopMontage()
        {
            activeMontageHandle = AssetHandle(0);
            montageElapsed = 0.0f;
            triggeredMontageNotifies.clear();
        }

        // Runtime root motion extracted by UpdateAnimations
        glm::vec3 lastRootMotionDelta = glm::vec3(0.0f);
        glm::quat lastRootMotionRotationDelta = glm::quat(1.0f, 0.0f, 0.0f, 0.0f);
        bool hasLastRootMotion = false;

        SkeletalMeshComponent() = default;
        COMPONENT_CLASS_TYPE(CompType_SkeletalMesh)
    };

    class RigidbodyComponent : public IComponent
    {
    public:
        using CollisionGroup = uint32_t;

        physics::MotionQuality motionQuality = physics::MotionQuality::Discrete;
        physics::BodyType bodyType = physics::BodyType::Static;
        uint32_t layer = 0;

        bool useGravity = true;
        bool rotateX = true, rotateY = true, rotateZ = true;
        bool moveX = true, moveY = true, moveZ = true;
        bool allowSleeping = true;
        bool isSensor = false;
        bool retainAcceleration = false;
		bool applyGyroscopicForce = false;

        float mass = 1.0f;
        float gravityFactor = 1.0f;
		float linearDamping = 0.0f;
		float angularDamping = 0.05f;
		float friction = 0.2f;
		float restitution = 0.0f;
		float maxLinearVelocity = 500.0f; // Jolt's default
		float maxAngularVelocity = 0.25f * 3.14159265358979323846f * 60.0f; // Jolt's default - JPH_PI

        glm::vec3 angularVelocity = { 0.0f, 0.0f, 0.0f };
        glm::vec3 linearVelocity = { 0.0f, 0.0f, 0.0f };
        glm::vec3 centerMass = { 0.0f, 0.0f, 0.0f };

        WeakRef<physics::PhysicsDynamicActor> dynamicActor;
        WeakRef<physics::PhysicsStaticActor> staticActor;
        bool isGizmoDragging = false;

        RigidbodyComponent() = default;
        RigidbodyComponent(const RigidbodyComponent &other)
            : motionQuality(other.motionQuality)
            , bodyType(other.bodyType)
            , layer(other.layer)
            , useGravity(other.useGravity)
            , rotateX(other.rotateX), rotateY(other.rotateY), rotateZ(other.rotateZ)
            , moveX(other.moveX), moveY(other.moveY), moveZ(other.moveZ)
            , allowSleeping(other.allowSleeping)
            , isSensor(other.isSensor)
            , retainAcceleration(other.retainAcceleration)
            , applyGyroscopicForce(other.applyGyroscopicForce)
            , mass(other.mass)
            , gravityFactor(other.gravityFactor)
            , linearDamping(other.linearDamping)
            , angularDamping(other.angularDamping)
            , friction(other.friction)
            , restitution(other.restitution)
            , maxLinearVelocity(other.maxLinearVelocity)
            , maxAngularVelocity(other.maxAngularVelocity)
            , angularVelocity(other.angularVelocity)
            , linearVelocity(other.linearVelocity)
            , centerMass(other.centerMass)
            , dynamicActor(other.dynamicActor)
            , staticActor(other.staticActor)
            , isGizmoDragging(other.isGizmoDragging)
        {
        }

        RigidbodyComponent &operator=(const RigidbodyComponent &other)
        {
            if (this != &other)
            {
                motionQuality = other.motionQuality;
                bodyType = other.bodyType;
                layer = other.layer;
                useGravity = other.useGravity;
                rotateX = other.rotateX; rotateY = other.rotateY; rotateZ = other.rotateZ;
                moveX = other.moveX; moveY = other.moveY; moveZ = other.moveZ;
                allowSleeping = other.allowSleeping;
                isSensor = other.isSensor;
                retainAcceleration = other.retainAcceleration;
                applyGyroscopicForce = other.applyGyroscopicForce;
                mass = other.mass;
                gravityFactor = other.gravityFactor;
                linearDamping = other.linearDamping;
                angularDamping = other.angularDamping;
                friction = other.friction;
                restitution = other.restitution;
                maxLinearVelocity = other.maxLinearVelocity;
                maxAngularVelocity = other.maxAngularVelocity;
                angularVelocity = other.angularVelocity;
                linearVelocity = other.linearVelocity;
                centerMass = other.centerMass;
                dynamicActor = other.dynamicActor;
                staticActor = other.staticActor;
                isGizmoDragging = other.isGizmoDragging;
            }
            return *this;
        }

        COMPONENT_CLASS_TYPE(CompType_Rigidbody)
    };

    class PhysicsColliderComponent
    {
    public:
		glm::vec3 center = { 0.0f, 0.0f, 0.0f };
        bool editBounds = false; // Transient editor toggle to enable interactive collider bound sizing
        WeakRef<physics::PhysicsCollider> collider;

        PhysicsColliderComponent() = default;
        PhysicsColliderComponent(const PhysicsColliderComponent &other)
            : center(other.center)
            , editBounds(other.editBounds)
            , collider(other.collider)
        {
        }

        PhysicsColliderComponent &operator=(const PhysicsColliderComponent &other)
        {
            if (this != &other)
            {
                center = other.center;
                editBounds = other.editBounds;
                collider = other.collider;
            }
            return *this;
        }
    };

    class BoxColliderComponent : public PhysicsColliderComponent, public IComponent
    {
    public:
        glm::vec3 scale = { 1.0f, 1.0f, 1.0f };

        BoxColliderComponent() = default;

        COMPONENT_CLASS_TYPE(CompType_BoxCollider)
    };

    class PlaneColliderComponent : public PhysicsColliderComponent, public IComponent
    {
    public:
        glm::vec3 scale = { 1.0f, 1.0f, 1.0f };

        PlaneColliderComponent() = default;

        COMPONENT_CLASS_TYPE(CompType_PlaneCollider)
    };

    class SphereColliderComponent: public PhysicsColliderComponent, public IComponent
    {
    public:
        float radius = 1.0f;

        SphereColliderComponent() = default;

        COMPONENT_CLASS_TYPE(CompType_SphereCollider)
    };

    class CapsuleColliderComponent : public PhysicsColliderComponent, public IComponent
    {
    public:
        float radius = 0.5f;
        float height = 2.0f;

        CapsuleColliderComponent() = default;

        COMPONENT_CLASS_TYPE(CompType_CapsuleCollider)
    };

    enum class CharacterRootMotionMode : uint8_t
    {
        VelocityOnly = 0,
        RootMotionFull = 1,
        RootMotionXYGravity = 2
    };

    class CharacterControllerComponent : public PhysicsColliderComponent, public IComponent
    {
    public:
        float radius = 0.5f;
        float height = 2.0f;
        float maxStepHeight = 0.4f;
        float stickToFloorStepDown = 0.4f;
        float maxSlopeAngle = 45.0f; // in degrees
        float mass = 80.0f;
        float friction = 0.2f;
        float gravityFactor = 1.0f;
        uint32_t layer = 3; // Default Player layer

        // M1.3 Action-feel parameters (serialized)
        float coyoteTime = 0.12f;
        float jumpBufferTime = 0.12f;
        float airControlFactor = 0.45f;
        float slopeSlideSpeed = 3.5f;
        bool inheritMovingPlatformRotation = true;
        CharacterRootMotionMode rootMotionMode = CharacterRootMotionMode::RootMotionXYGravity;

        glm::vec3 up = { 0.0f, 1.0f, 0.0f };
        glm::vec3 linearVelocity = { 0.0f, 0.0f, 0.0f };
        glm::vec3 desiredVelocity = { 0.0f, 0.0f, 0.0f };

        // Runtime action-feel state (not serialized)
        float timeSinceGrounded = 999.0f;
        float jumpBufferRemaining = 0.0f;
        float pendingJumpSpeed = 0.0f;
        physics::GroundState groundState = physics::GroundState::InAir;

        void RequestJump(float jumpSpeed)
        {
            jumpBufferRemaining = std::max(0.01f, jumpBufferTime);
            pendingJumpSpeed = jumpSpeed;
        }

        bool CanJump() const
        {
            return (groundState == physics::GroundState::OnGround) || (timeSinceGrounded <= coyoteTime);
        }

        WeakRef<physics::PhysicsCharacterController> character;

        CharacterControllerComponent() = default;
        CharacterControllerComponent(const CharacterControllerComponent &other)
            : PhysicsColliderComponent(other)
            , radius(other.radius)
            , height(other.height)
            , maxStepHeight(other.maxStepHeight)
            , stickToFloorStepDown(other.stickToFloorStepDown)
            , maxSlopeAngle(other.maxSlopeAngle)
            , mass(other.mass)
            , friction(other.friction)
            , gravityFactor(other.gravityFactor)
            , layer(other.layer)
            , coyoteTime(other.coyoteTime)
            , jumpBufferTime(other.jumpBufferTime)
            , airControlFactor(other.airControlFactor)
            , slopeSlideSpeed(other.slopeSlideSpeed)
            , inheritMovingPlatformRotation(other.inheritMovingPlatformRotation)
            , rootMotionMode(other.rootMotionMode)
            , up(other.up)
            , linearVelocity(other.linearVelocity)
            , desiredVelocity(other.desiredVelocity)
            , timeSinceGrounded(other.timeSinceGrounded)
            , jumpBufferRemaining(other.jumpBufferRemaining)
            , pendingJumpSpeed(other.pendingJumpSpeed)
            , groundState(other.groundState)
            , character(other.character)
        {
        }

        CharacterControllerComponent &operator=(const CharacterControllerComponent &other)
        {
            if (this != &other)
            {
                PhysicsColliderComponent::operator=(other);
                radius = other.radius;
                height = other.height;
                maxStepHeight = other.maxStepHeight;
                stickToFloorStepDown = other.stickToFloorStepDown;
                maxSlopeAngle = other.maxSlopeAngle;
                mass = other.mass;
                friction = other.friction;
                gravityFactor = other.gravityFactor;
                layer = other.layer;
                coyoteTime = other.coyoteTime;
                jumpBufferTime = other.jumpBufferTime;
                airControlFactor = other.airControlFactor;
                slopeSlideSpeed = other.slopeSlideSpeed;
                inheritMovingPlatformRotation = other.inheritMovingPlatformRotation;
                rootMotionMode = other.rootMotionMode;
                up = other.up;
                linearVelocity = other.linearVelocity;
                desiredVelocity = other.desiredVelocity;
                timeSinceGrounded = other.timeSinceGrounded;
                jumpBufferRemaining = other.jumpBufferRemaining;
                pendingJumpSpeed = other.pendingJumpSpeed;
                groundState = other.groundState;
                character = other.character;
            }
            return *this;
        }

        COMPONENT_CLASS_TYPE(CompType_CharacterController)
    };

    class MeshColliderComponent : public PhysicsColliderComponent, public IComponent
    {
    public:
        std::vector<glm::vec3> vertices;
        std::vector<uint32_t> indices;
        bool convex = false; // Whether to use convex hull or triangle mesh

        MeshColliderComponent() = default;

        COMPONENT_CLASS_TYPE(CompType_MeshCollider)
    };

    class HeightFieldColliderComponent : public PhysicsColliderComponent, public IComponent
    {
    public:
        uint32_t sampleCount = 0;
        glm::vec3 scale = { 1.0f, 1.0f, 1.0f };
        std::vector<float> heights;

        HeightFieldColliderComponent() = default;

        COMPONENT_CLASS_TYPE(CompType_HeightFieldCollider)
    };

    class PhysicsJointComponent : public IComponent
    {
    public:
        UUID connectedEntity = UUID(0);
        physics::JointDesc desc;
        WeakRef<physics::PhysicsJoint> runtimeJoint;

        PhysicsJointComponent() = default;

        PhysicsJointComponent(const PhysicsJointComponent &other)
            : connectedEntity(other.connectedEntity)
            , desc(other.desc)
            , runtimeJoint(other.runtimeJoint)
        {
        }

        PhysicsJointComponent &operator=(const PhysicsJointComponent &other)
        {
            if (this != &other)
            {
                connectedEntity = other.connectedEntity;
                desc = other.desc;
                runtimeJoint = other.runtimeJoint;
            }
            return *this;
        }

        COMPONENT_CLASS_TYPE(CompType_PhysicsJoint)
    };

    class AudioSourceComponent : public IComponent
    {
    public:
        enum class DspType : uint8_t
        {
            Reverb = 0,
            Distortion,
            Chorus,
            Compressor,
            Delay,
        };

        struct DspSettings
        {
            DspType type = DspType::Reverb;
            bool enabled = true;

            float reverbDecayTime = 1500.0f;
            float reverbEarlyDelay = 20.0f;
            float reverbLateDelay = 40.0f;
            float reverbHighFrequencyReference = 5000.0f;
            float reverbDiffusion = 50.0f;
            float reverbDensity = 50.0f;
            float reverbLowShelfGain = 250.0f;
            float reverbHighCut = 20000.0f;
            float reverbDryLevel = 0.0f;
            float reverbWetLevel = -6.0f;

            float distortionLevel = 0.5f;

            float chorusMix = 50.0f;
            float chorusRate = 0.8f;
            float chorusDepth = 3.0f;

            float compressorThreshold = 0.0f;
            float compressorRatio = 2.5f;
            float compressorRelease = 100.0f;
            float compressorGainMakeup = 0.0f;
            bool compressorUseSidechain = false;

            float delayMs = 250.0f;
            float delayFeedback = 20.0f;
        };

        enum class AudioRolloffMode : uint8_t
        {
            Inverse = 0,
            Linear = 1,
            LinearSquare = 2,
            InverseTapered = 3
        };

        AssetHandle handle = AssetHandle(0);

        float volume = 1.0f;
        float pitch = 1.0f;
        float pan = 0.0f;
        bool playOnStart = false;
        bool loop = false;
        bool spatial = false;
        float minDistance = 1.0f;
        float maxDistance = 50.0f;
        AudioRolloffMode rolloffMode = AudioRolloffMode::Inverse;
        std::string mixerBus = "SFX";

        // Jolt physics occlusion raycast
        bool enableOcclusion = false;
        float occlusionStrength = 0.65f;
        float occlusionSmoothSpeed = 8.0f;

        std::vector<DspSettings> dsps;

        // Runtime transient state (not serialized)
        glm::vec3 runtimePrevPos = glm::vec3(0.0f);
        bool runtimeHasPrevPos = false;
        float runtimeOcclusion = 0.0f;

        AudioSourceComponent() = default;

        COMPONENT_CLASS_TYPE(CompType_AudioSource)
    };

    class AudioListenerComponent : public IComponent
    {
    public:
        bool enabled = true;
        bool primary = true;
        float dopplerScale = 1.0f;
        float distanceFactor = 1.0f;
        float rolloffScale = 1.0f;

        // Runtime transient state (not serialized)
        glm::vec3 runtimePrevPos = glm::vec3(0.0f);
        bool runtimeHasPrevPos = false;

        AudioListenerComponent() = default;

        COMPONENT_CLASS_TYPE(CompType_AudioListener)
    };

    class ScriptComponent : public IComponent
    {
    public:
        AssetHandle scriptHandle = AssetHandle(0);
        std::string className = "EMPTY";
        Ref<ScriptInstance> runtimeScriptInstance = nullptr;

        ScriptComponent() = default;
        COMPONENT_CLASS_TYPE(CompType_Script)
    };

    class LuaScriptComponent : public IComponent
    {
    public:
        AssetHandle scriptHandle = AssetHandle(0);
        std::filesystem::path scriptPath;
        std::unordered_map<std::string, LuaSerializedField> fields;

        LuaScriptComponent() = default;
        COMPONENT_CLASS_TYPE(CompType_LuaScript)
    };

    class TerrainComponent : public IComponent
    {
    public:
        uint32_t resolution = 64;
        float worldSize = 100.0f;
        float maxHeight = 50.0f;
        float noiseFrequency = 0.6f;
        int noiseSeed = 1337;
        uint32_t chunkCount = 4;
        uint32_t lodLevels = 3;

        float lodMaxPixelError = 2.0f;
        float lodBias = 0.0f;
        float skirtDepth = 2.0f;
        float maxVisibleDistance = 2000.0f;
        float autoRuleBlend = 1.0f;
        bool enableFrustumCulling = true;
        bool enableHorizonCulling = true;
        bool enableHiZCulling = true;
        bool enableRVT = false;
        bool enableTileStreaming = false;
        bool foliageEnabled = true;

        // TODO: heightmap handle should takes image or .ter file from ContentBrowser
        AssetHandle heightmapHandle = AssetHandle(0);
        AssetHandle materialHandle = AssetHandle(0);

        Ref<TerrainData> data = nullptr;
        std::vector<TerrainChunk> chunks;
        bool gpuInitialized = false;
        WeakRef<physics::PhysicsCollider> collider;

        // GPU-driven heightmap/splat/foliage resources
        Ref<Texture> heightmapTexture;
        Ref<Texture> splatTexture0;
        Ref<Texture> splatTexture1;
        Ref<Texture> foliageMaskTexture;
        Ref<ConstantBuffer> terrainMaterialBuffer;
        Ref<BindingSet> terrainBindingSet;
        Texture *terrainBindingEnvKey = nullptr;
        Texture *terrainBindingShadowKey = nullptr;

        TerrainComponent() = default;
        ~TerrainComponent()
        {
            ReleaseGPU();
        }

        void ReleaseGPU()
        {
            for (auto &chunk : chunks)
            {
                chunk.primitive.reset();
                for (auto &ib : chunk.lodIndexBuffers)
                {
                    ib.reset();
                }
                chunk.lodIndexCounts.fill(0);
                chunk.stitchIndexBuffers.clear();
                chunk.stitchIndexCounts.clear();
            }
            chunks.clear();
            heightmapTexture.reset();
            splatTexture0.reset();
            splatTexture1.reset();
            foliageMaskTexture.reset();
            terrainMaterialBuffer.reset();
            terrainBindingSet.reset();
            terrainBindingEnvKey = nullptr;
            terrainBindingShadowKey = nullptr;
            gpuInitialized = false;
        }

        COMPONENT_CLASS_TYPE(CompType_Terrain)
    };

    class Animator2DComponent : public IComponent
    {
    public:
        AssetHandle controllerHandle = AssetHandle(0);

        // Runtime state (not serialized except currentStateName)
        std::string currentStateName;
        float stateElapsed = 0.0f;  // absolute time in current state (seconds)
        float stateNormalized = 0.0f;  // normalized time [0..1]

        // Per-entity animation runtime (copy of Animation2D playback state)
        int   currentFrame = 0;
        float elapsed = 0.0f;

        Animator2DComponent() = default;

        COMPONENT_CLASS_TYPE(CompType_Animator2D)
    };

    class PrefabComponent : public IComponent
    {
    public:
        AssetHandle prefabHandle = AssetHandle(0);
        UUID prefabEntityUUID = UUID(0);
        bool isRoot = false;

        PrefabComponent() = default;
        PrefabComponent(AssetHandle handle, UUID entityUUID = UUID(0), bool isRootEntity = false)
            : prefabHandle(handle), prefabEntityUUID(entityUUID), isRoot(isRootEntity) {}

        COMPONENT_CLASS_TYPE(CompType_Prefab)
    };

    class ParticleSystemComponent : public IComponent
    {
    public:
        ParticleEmitterSettings settings = ParticleEmitterSettings::CreateFire();
        Ref<ParticleSystem> system = nullptr;
        bool isPlaying = true;

        ParticleSystemComponent() = default;

        COMPONENT_CLASS_TYPE(CompType_ParticleSystem)
    };

    enum NetCompFlag : uint32_t
    {
        NetComp_None                = 0,
        NetComp_Transform           = 1 << 0,
        NetComp_PointLight          = 1 << 1,
        NetComp_DirectionalLight    = 1 << 2,
        NetComp_SpotLight           = 1 << 3,
        NetComp_Sprite2D            = 1 << 4,
        NetComp_Circle2D            = 1 << 5,
        NetComp_Text                = 1 << 6,
        NetComp_StaticMesh          = 1 << 7,
        NetComp_AudioSource         = 1 << 8,
        NetComp_Rigidbody           = 1 << 9,
        NetComp_Camera              = 1 << 10,
        NetComp_CharacterController = 1 << 11,
        NetComp_All                 = 0xFFFFFFFF
    };

    class NetworkIdentityComponent final : public IComponent
    {
    public:
        uint64_t netId = 0;         // Network Unique ID (assigned by server)
        uint32_t ownerClient = 0;   // 0 = server, > 0 = client id
        bool isLocalPlayer = false; // true if controlled locally by this client
        bool replicate = true;      // whether this entity replicates state
        std::string prefab;         // prefab/template identifier for spawning
        float replicatedMovementSpeed = 0.0f;
        bool replicatedIsGrounded = false;

        uint32_t syncComponentsMask = NetComp_All;
        uint32_t dirtyComponentsMask = 0;

        void MarkDirty(uint32_t flags = NetComp_All) { dirtyComponentsMask |= flags; }
        void ClearDirty() { dirtyComponentsMask = 0; }
        bool IsDirty(uint32_t flag) const { return (dirtyComponentsMask & flag) != 0; }

        NetworkIdentityComponent() = default;
        NetworkIdentityComponent(uint64_t id, uint32_t owner = 0, bool local = false, const std::string &prefabName = "")
            : netId(id), ownerClient(owner), isLocalPlayer(local), prefab(prefabName) {}

        COMPONENT_CLASS_TYPE(CompType_NetworkIdentity)
    };

    class VehicleComponent : public IComponent
    {
    public:
        physics::VehicleDesc desc = physics::VehicleDesc::DefaultFourWheel();
        physics::VehicleInput input;
        bool enabled = true;

        // Runtime transient state
        Ref<physics::PhysicsVehicle> runtimeVehicle;
        float runtimeSpeedKmh = 0.0f;
        float runtimeEngineRPM = 0.0f;
        int runtimeGear = 0;

        VehicleComponent() = default;
        COMPONENT_CLASS_TYPE(CompType_Vehicle)
    };

    class RagdollComponent : public IComponent
    {
    public:
        bool active = false;
        float totalMass = 70.0f;
        float blendWeight = 1.0f;
        uint32_t physicsLayer = 0;
        std::vector<RagdollBoneConfig> boneConfigs;

        // Runtime transient state
        Ref<RagdollInstance> runtimeRagdoll;
        bool runtimeWasActive = false;
        bool hasPendingImpulse = false;
        bool pendingImpulseAtPosition = false;
        glm::vec3 pendingImpulse{ 0.0f };
        glm::vec3 pendingImpulseWorldPos{ 0.0f };
        int32_t pendingImpulseJointIndex = -1;

        RagdollComponent() = default;
        COMPONENT_CLASS_TYPE(CompType_Ragdoll)
    };

    class NavMeshComponent : public IComponent
    {
    public:
        NavBuildSettings settings;
        bool drawDebug = true;
        bool autoBakeOnStart = false;

        // Runtime/baked navigation mesh
        Ref<NavMesh> navMesh = CreateRef<NavMesh>();

        NavMeshComponent() = default;
        COMPONENT_CLASS_TYPE(CompType_NavMesh)
    };

    class NavAgentComponent : public IComponent
    {
    public:
        float radius = 0.4f;
        float height = 2.0f;
        float maxSpeed = 4.0f;
        float acceleration = 12.0f;
        float stoppingDistance = 0.25f;
        float avoidanceWeight = 1.0f;
        bool autoRotate = true;
        bool useRootMotion = false;
        float angularSpeed = 300.0f;
        bool drawDebug = true;
        glm::vec3 targetPosition = glm::vec3(0.0f);
        bool hasTarget = false;
        NavFacingMode facingMode = NavFacingMode::FaceVelocity;
        glm::vec3 faceTargetPosition = glm::vec3(0.0f);

        // Runtime path state
        std::vector<glm::vec3> currentPath;
        size_t pathCursor = 0;
        glm::vec3 runtimeVelocity = glm::vec3(0.0f);
        glm::vec3 desiredVelocity = glm::vec3(0.0f);
        float remainingDistance = 0.0f;
        bool wasStuck = false;
        uint32_t repathCount = 0;

        NavAgentComponent() = default;
        COMPONENT_CLASS_TYPE(CompType_NavAgent)
    };

    class BehaviorTreeComponent : public IComponent
    {
    public:
        bool enabled = true;
        bool autoUpdatePerception = true;
        float tickInterval = 0.0f; // 0 = every frame
        std::string treeName = "DefaultAI";
        UUID perceptionTargetUUID = UUID(0); // 0 = auto-discover Player / first CharacterController

        // Runtime transient state
        Ref<BehaviorTreeRunner> runner = CreateRef<BehaviorTreeRunner>();
        AIPerception perception;
        float runtimeTimer = 0.0f;
        bool prevCanSeeTarget = false;

        BehaviorTreeComponent() = default;
        COMPONENT_CLASS_TYPE(CompType_BehaviorTree)
    };

    class DecalComponent : public IComponent
    {
    public:
        AssetHandle albedoTexture = AssetHandle(0);
        AssetHandle normalTexture = AssetHandle(0);
        AssetHandle roughnessTexture = AssetHandle(0);

        glm::vec4 tint = glm::vec4(1.0f);
        glm::vec3 boxExtents = glm::vec3(1.0f, 1.0f, 1.0f);
        float opacity = 1.0f;
        float roughnessOverride = -1.0f; // < 0 keeps base roughness
        float metallicOverride = -1.0f;  // < 0 keeps base metallic
        float angleFadeThreshold = 0.25f;
        int32_t sortPriority = 0;
        bool visible = true;
        float lifetime = 0.0f;        // 0 = infinite
        float fadeOutDuration = 0.5f;
        float runtimeAge = 0.0f;

        DecalComponent() = default;
        COMPONENT_CLASS_TYPE(CompType_Decal)
    };

    enum class VirtualCameraMode : uint8_t
    {
        ThirdPersonOrbit = 0,
        FirstPerson = 1,
        LockOn = 2,
        FixedCutscene = 3,
        RailDolly = 4
    };

    enum class CameraBlendCurve : uint8_t
    {
        Linear = 0,
        EaseInOut = 1,
        CubicOut = 2,
        SmoothStep = 3
    };

    class VirtualCameraComponent : public IComponent
    {
    public:
        int32_t priority = 0;
        bool active = true;
        VirtualCameraMode mode = VirtualCameraMode::ThirdPersonOrbit;
        float fov = 60.0f;
        float nearClip = 0.1f;
        float farClip = 1000.0f;
        float blendDuration = 0.3f;
        CameraBlendCurve blendCurve = CameraBlendCurve::EaseInOut;
        UUID followTargetUUID = UUID(0);
        UUID lookAtTargetUUID = UUID(0);
        glm::vec3 followOffset = glm::vec3(0.0f, 1.6f, 0.0f);
        float softZoneDeadband = 0.0f;
        float leadAheadFactor = 0.0f;
        float damping = 10.0f;
        float dynamicFovOffset = 0.0f;
        float yaw = 0.0f;   // degrees
        float pitch = -15.0f; // degrees

        VirtualCameraComponent() = default;
        COMPONENT_CLASS_TYPE(CompType_VirtualCamera)
    };

    class SpringArmComponent : public IComponent
    {
    public:
        float targetArmLength = 4.0f;
        float probeRadius = 0.22f;
        uint32_t collisionLayerMask = 0xFFFFFFFFu;
        float pullInSpeed = 28.0f;
        float easeOutSpeed = 6.0f;
        float minDitherDistance = 1.2f;
        glm::vec3 socketOffset = glm::vec3(0.0f, 0.2f, 0.0f);

        // Runtime transient state (not serialized)
        float currentArmLength = 4.0f;

        SpringArmComponent() = default;
        COMPONENT_CLASS_TYPE(CompType_SpringArm)
    };

    enum class TimeGroup : uint8_t
    {
        Default = 0,
        Player = 1,
        Enemy = 2,
        VFX = 3,
        UI = 4,
        Camera = 5
    };

    static constexpr uint32_t kAllCombatTimeMask =
        (1u << static_cast<uint32_t>(TimeGroup::Default)) |
        (1u << static_cast<uint32_t>(TimeGroup::Player)) |
        (1u << static_cast<uint32_t>(TimeGroup::Enemy));

    class TimeDilationComponent : public IComponent
    {
    public:
        float localTimeScale = 1.0f;
        TimeGroup group = TimeGroup::Default;

        TimeDilationComponent() = default;
        COMPONENT_CLASS_TYPE(CompType_TimeDilation)
    };

    class GameplayTagComponent : public IComponent
    {
    public:
        std::vector<std::string> tags;

        void AddTag(const std::string &tag)
        {
            if (tag.empty()) return;
            if (std::find(tags.begin(), tags.end(), tag) == tags.end())
                tags.push_back(tag);
        }

        void RemoveTag(const std::string &tag)
        {
            std::erase(tags, tag);
        }

        void ClearTags() { tags.clear(); }

        static bool TagMatches(const std::string &candidate, const std::string &query)
        {
            if (candidate == query) return true;
            if (candidate.size() > query.size() &&
                candidate.compare(0, query.size(), query) == 0 &&
                candidate[query.size()] == '.')
            {
                return true;
            }
            return false;
        }

        bool HasTag(const std::string &query) const
        {
            if (query.empty()) return false;
            for (const auto &t : tags)
                if (TagMatches(t, query)) return true;
            return false;
        }

        bool HasAny(const std::vector<std::string> &queries) const
        {
            for (const auto &q : queries)
                if (HasTag(q)) return true;
            return false;
        }

        bool HasAll(const std::vector<std::string> &queries) const
        {
            for (const auto &q : queries)
                if (!HasTag(q)) return false;
            return true;
        }

        GameplayTagComponent() = default;
        COMPONENT_CLASS_TYPE(CompType_GameplayTag)
    };

    class VfxEffectComponent : public IComponent
    {
    public:
        AssetHandle effectHandle = AssetHandle(0);
        bool playOnStart = true;
        bool loop = false;
        float speed = 1.0f;
        float scale = 1.0f;
        glm::vec4 tint = glm::vec4(1.0f);
        glm::vec4 dynamicInput = glm::vec4(0.0f);
        bool autoDestroy = false;

        // Runtime state (not serialized)
        int32_t runtimeHandle = -1;
        bool runtimePlaying = false;
        bool runtimePlayRequested = false;
        bool runtimeStopRequested = false;
        bool runtimeStartedOnce = false;

        VfxEffectComponent() = default;
        COMPONENT_CLASS_TYPE(CompType_VfxEffect)
    };

    class TrailRendererComponent : public IComponent
    {
    public:
        bool emitting = true;
        float lifetime = 0.35f;
        float minVertexDistance = 0.04f;
        float startWidth = 0.25f;
        float endWidth = 0.02f;
        glm::vec4 startColor = glm::vec4(1.0f, 0.9f, 0.6f, 0.95f);
        glm::vec4 endColor = glm::vec4(1.0f, 0.3f, 0.1f, 0.0f);
        AssetHandle textureHandle = AssetHandle(0);
        std::string socketName;
        glm::vec3 offset = glm::vec3(0.0f);
        uint32_t maxPoints = 64;
        bool additive = true;

        TrailRendererComponent() = default;
        COMPONENT_CLASS_TYPE(CompType_TrailRenderer)
    };

    class AudioReverbZoneComponent : public IComponent
    {
    public:
        bool enabled = true;
        float minDistance = 3.0f;
        float maxDistance = 15.0f;
        float decayTime = 1500.0f;
        float earlyDelay = 20.0f;
        float lateDelay = 40.0f;
        float highCut = 5000.0f;
        float diffusion = 100.0f;
        float density = 100.0f;
        float wetLevel = -6.0f;
        float dryLevel = 0.0f;
        int32_t priority = 0;

        // Runtime opaque handle to FMOD::Reverb3D (not serialized)
        void *runtimeReverb3D = nullptr;

        AudioReverbZoneComponent() = default;
        COMPONENT_CLASS_TYPE(CompType_AudioReverbZone)
    };

    class SaveableEntityComponent : public IComponent
    {
    public:
        std::string saveKey;
        bool saveTransform = true;
        bool saveVisibility = true;
        bool saveTags = true;
        std::string customStateJson;

        SaveableEntityComponent() = default;
        COMPONENT_CLASS_TYPE(CompType_SaveableEntity)
    };

    class StreamingVolumeComponent : public IComponent
    {
    public:
        UUID targetCellId = UUID(0);
        bool loadOnEnter = true;
        bool unloadOnExit = true;
        float triggerRadius = 15.0f;
        bool runtimeInside = false;

        StreamingVolumeComponent() = default;
        COMPONENT_CLASS_TYPE(CompType_StreamingVolume)
    };

}

#endif
