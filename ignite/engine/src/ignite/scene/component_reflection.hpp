// Copyright (c) 2026 Evangelion Manuhutu
#pragma once
#ifndef IGN_COMPONENT_REFLECTION_HPP
#define IGN_COMPONENT_REFLECTION_HPP

#include "ignite/core/base.hpp"
#include "ignite/scene/icomponent.hpp"

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace ignite
{
    enum class ReflectFieldType : uint8_t
    {
        Bool = 0,
        Int32,
        UInt32,
        Float,
        Vec2,
        Vec3,
        Vec4,
        Quat,
        String,
        AssetHandle,
        EntityUUID,
        Enum
    };

    struct ReflectFieldDesc
    {
        std::string name;
        std::string displayName;
        std::string category;
        ReflectFieldType type = ReflectFieldType::Float;
        size_t offset = 0;
        float minValue = 0.0f;
        float maxValue = 0.0f;
        float dragSpeed = 0.025f;
        bool readOnly = false;
        bool serialize = true;
        bool exposeToScript = true;
    };

    struct ReflectComponentDesc
    {
        CompType compType = CompType_Invalid;
        std::string cppName;
        std::string displayName;
        std::string luaName;
        std::string csharpName;
        std::vector<ReflectFieldDesc> fields;
    };

    class IGN_API ComponentReflectionRegistry
    {
    public:
        static ComponentReflectionRegistry &Get();

        void RegisterComponent(ReflectComponentDesc desc);
        const ReflectComponentDesc *FindComponent(CompType type) const;
        const ReflectComponentDesc *FindComponentByName(std::string_view name) const;
        const std::vector<ReflectComponentDesc> &GetAllComponents() const { return m_Components; }

        void EnsureBuiltInRegistered();

    private:
        ComponentReflectionRegistry() = default;

        std::vector<ReflectComponentDesc> m_Components;
        bool m_Initialized = false;
    };
}

#endif
