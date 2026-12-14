// Copyright (c) 2026 Evangelion Manuhutu

#include "ignite_pch.hpp"
#include "component_reflection.hpp"
#include "component.hpp"

namespace ignite
{
    ComponentReflectionRegistry &ComponentReflectionRegistry::Get()
    {
        static ComponentReflectionRegistry s_Instance;
        return s_Instance;
    }

    void ComponentReflectionRegistry::RegisterComponent(ReflectComponentDesc desc)
    {
        for (auto &existing : m_Components)
        {
            if (existing.compType == desc.compType)
            {
                existing = std::move(desc);
                return;
            }
        }
        m_Components.push_back(std::move(desc));
    }

    const ReflectComponentDesc *ComponentReflectionRegistry::FindComponent(CompType type) const
    {
        for (const auto &c : m_Components)
        {
            if (c.compType == type)
                return &c;
        }
        return nullptr;
    }

    const ReflectComponentDesc *ComponentReflectionRegistry::FindComponentByName(std::string_view name) const
    {
        for (const auto &c : m_Components)
        {
            if (c.cppName == name || c.displayName == name || c.luaName == name || c.csharpName == name)
                return &c;
        }
        return nullptr;
    }

    void ComponentReflectionRegistry::EnsureBuiltInRegistered()
    {
        if (m_Initialized)
            return;
        m_Initialized = true;

        RegisterComponent({
            CompType_Transform, "TransformComponent", "Transform", "Transform", "TransformComponent",
            {
                { "translation", "Translation", "Local", ReflectFieldType::Vec3, offsetof(TransformComponent, local) + offsetof(Transform, translation), 0.0f, 0.0f, 0.025f },
                { "rotation",    "Rotation",    "Local", ReflectFieldType::Quat, offsetof(TransformComponent, local) + offsetof(Transform, rotation),    0.0f, 0.0f, 0.025f },
                { "scale",       "Scale",       "Local", ReflectFieldType::Vec3, offsetof(TransformComponent, local) + offsetof(Transform, scale),       0.0f, 0.0f, 0.025f },
            }
        });

        RegisterComponent({
            CompType_Rendering, "RenderingComponent", "Rendering", "Rendering", "RenderingComponent",
            {
                { "visible",       "Visible",       "General", ReflectFieldType::Bool, offsetof(RenderingComponent, visible) },
                { "castShadow",    "Cast Shadow",   "General", ReflectFieldType::Bool, offsetof(RenderingComponent, castShadow) },
                { "receiveShadow", "Receive Shadow","General", ReflectFieldType::Bool, offsetof(RenderingComponent, receiveShadow) },
                { "contributeGI",  "Contribute GI", "GI",      ReflectFieldType::Bool, offsetof(RenderingComponent, contributeGI) },
                { "receiveGI",     "Receive GI",    "GI",      ReflectFieldType::Bool, offsetof(RenderingComponent, receiveGI) },
            }
        });

        RegisterComponent({
            CompType_AudioListener, "AudioListenerComponent", "Audio Listener", "AudioListener", "AudioListenerComponent",
            {
                { "enabled",        "Enabled",         "Audio", ReflectFieldType::Bool,  offsetof(AudioListenerComponent, enabled) },
                { "primary",        "Primary",         "Audio", ReflectFieldType::Bool,  offsetof(AudioListenerComponent, primary) },
                { "dopplerScale",   "Doppler Scale",   "Audio", ReflectFieldType::Float, offsetof(AudioListenerComponent, dopplerScale),   0.0f, 10.0f, 0.05f },
                { "distanceFactor", "Distance Factor", "Audio", ReflectFieldType::Float, offsetof(AudioListenerComponent, distanceFactor), 0.01f, 100.0f, 0.05f },
                { "rolloffScale",   "Rolloff Scale",   "Audio", ReflectFieldType::Float, offsetof(AudioListenerComponent, rolloffScale),   0.0f, 10.0f, 0.05f },
            }
        });

        RegisterComponent({
            CompType_AudioSource, "AudioSourceComponent", "Audio Source", "AudioSource", "AudioSourceComponent",
            {
                { "handle",      "Audio Asset",   "Audio", ReflectFieldType::AssetHandle, offsetof(AudioSourceComponent, handle) },
                { "volume",      "Volume",        "Audio", ReflectFieldType::Float,       offsetof(AudioSourceComponent, volume),      0.0f, 2.0f, 0.01f },
                { "pitch",       "Pitch",         "Audio", ReflectFieldType::Float,       offsetof(AudioSourceComponent, pitch),       0.1f, 4.0f, 0.01f },
                { "pan",         "Pan",           "Audio", ReflectFieldType::Float,       offsetof(AudioSourceComponent, pan),        -1.0f, 1.0f, 0.01f },
                { "playOnStart", "Play On Start", "Audio", ReflectFieldType::Bool,        offsetof(AudioSourceComponent, playOnStart) },
                { "loop",        "Loop",          "Audio", ReflectFieldType::Bool,        offsetof(AudioSourceComponent, loop) },
                { "spatial",     "Spatial 3D",    "Audio", ReflectFieldType::Bool,        offsetof(AudioSourceComponent, spatial) },
                { "minDistance", "Min Distance",  "3D",    ReflectFieldType::Float,       offsetof(AudioSourceComponent, minDistance), 0.01f, 1000.0f, 0.1f },
                { "maxDistance", "Max Distance",  "3D",    ReflectFieldType::Float,       offsetof(AudioSourceComponent, maxDistance), 0.1f, 10000.0f, 0.5f },
            }
        });

        RegisterComponent({
            CompType_Rigidbody, "RigidbodyComponent", "Rigid Body", "Rigidbody", "RigidbodyComponent",
            {
                { "mass",           "Mass",           "Physics", ReflectFieldType::Float, offsetof(RigidbodyComponent, mass),           0.001f, 100000.0f, 0.1f },
                { "friction",       "Friction",       "Physics", ReflectFieldType::Float, offsetof(RigidbodyComponent, friction),       0.0f, 10.0f, 0.025f },
                { "restitution",    "Restitution",    "Physics", ReflectFieldType::Float, offsetof(RigidbodyComponent, restitution),    0.0f, 1.0f, 0.025f },
                { "linearDamping",  "Linear Damping", "Physics", ReflectFieldType::Float, offsetof(RigidbodyComponent, linearDamping),  0.0f, 100.0f, 0.01f },
                { "angularDamping", "Angular Damping","Physics", ReflectFieldType::Float, offsetof(RigidbodyComponent, angularDamping), 0.0f, 100.0f, 0.01f },
                { "isSensor",       "Is Sensor",      "Physics", ReflectFieldType::Bool,  offsetof(RigidbodyComponent, isSensor) },
                { "useGravity",     "Use Gravity",    "Physics", ReflectFieldType::Bool,  offsetof(RigidbodyComponent, useGravity) },
            }
        });

        RegisterComponent({
            CompType_PointLight, "PointLightComponent", "Point Light", "PointLight", "PointLightComponent",
            {
                { "color",     "Color",     "Light", ReflectFieldType::Vec4,  offsetof(PointLightComponent, color) },
                { "intensity", "Intensity", "Light", ReflectFieldType::Float, offsetof(PointLightComponent, intensity), 0.0f, 1000.0f, 0.1f },
                { "range",     "Range",     "Light", ReflectFieldType::Float, offsetof(PointLightComponent, range),     0.01f, 1000.0f, 0.1f },
            }
        });

        RegisterComponent({
            CompType_SpotLight, "SpotLightComponent", "Spot Light", "SpotLight", "SpotLightComponent",
            {
                { "color",      "Color",       "Light", ReflectFieldType::Vec4,  offsetof(SpotLightComponent, color) },
                { "intensity",  "Intensity",   "Light", ReflectFieldType::Float, offsetof(SpotLightComponent, intensity),  0.0f, 1000.0f, 0.1f },
                { "range",      "Range",       "Light", ReflectFieldType::Float, offsetof(SpotLightComponent, range),      0.01f, 1000.0f, 0.1f },
                { "innerConeAngle", "Inner Angle", "Light", ReflectFieldType::Float, offsetof(SpotLightComponent, innerConeAngle), 0.0f, 89.0f, 0.25f },
                { "outerConeAngle", "Outer Angle", "Light", ReflectFieldType::Float, offsetof(SpotLightComponent, outerConeAngle), 0.0f, 90.0f, 0.25f },
            }
        });
    }
}
