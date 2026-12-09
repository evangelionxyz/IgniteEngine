// Copyright (c) 2026 Evangelion Manuhutu | IGNITE STUDIO

#pragma once
#ifndef IGN_EDITOR_INSPECTOR_COMPONENT_REGISTRY_HPP
#define IGN_EDITOR_INSPECTOR_COMPONENT_REGISTRY_HPP

#include "inspector_context.hpp"
#include <functional>
#include <vector>

namespace ignite
{
    struct ComponentDrawerEntry
    {
        CompType type = CompType_Invalid;
        const char *displayName = "";
        int order = 100;
        std::function<void(InspectorContext &)> drawFn;
    };

    class InspectorComponentRegistry
    {
    public:
        static InspectorComponentRegistry &Get();

        void Register(CompType type, const char *displayName, int order, std::function<void(InspectorContext &)> drawFn);
        void EnsureBuiltInDrawersRegistered();
        void DrawAllComponents(InspectorContext &ctx);

        const std::vector<ComponentDrawerEntry> &GetEntries() const { return m_Entries; }

    private:
        InspectorComponentRegistry() = default;

        std::vector<ComponentDrawerEntry> m_Entries;
        bool m_BuiltInRegistered = false;
    };

    // Per-domain drawer registration functions (implemented under panels/inspector/components/)
    void RegisterCoreComponentDrawers(InspectorComponentRegistry &registry);
    void RegisterLightingComponentDrawers(InspectorComponentRegistry &registry);
    void Register2DComponentDrawers(InspectorComponentRegistry &registry);
    void RegisterMeshComponentDrawers(InspectorComponentRegistry &registry);
    void RegisterCameraComponentDrawers(InspectorComponentRegistry &registry);
    void RegisterPhysicsComponentDrawers(InspectorComponentRegistry &registry);
    void RegisterAudioComponentDrawers(InspectorComponentRegistry &registry);
    void RegisterScriptingComponentDrawers(InspectorComponentRegistry &registry);
    void RegisterWorldComponentDrawers(InspectorComponentRegistry &registry);
}

#endif
