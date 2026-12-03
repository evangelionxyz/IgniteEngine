// Copyright (c) 2026 Evangelion Manuhutu
#pragma once
#ifndef IGN_GAME_UI_SYSTEM_HPP
#define IGN_GAME_UI_SYSTEM_HPP

#include "ignite/core/subsystem.hpp"

#include <SDL3/SDL_events.h>
#include <cstdint>
#include <filesystem>
#include <mutex>
#include <string>

namespace Rml
{
    class Context;
}

namespace ignite
{
    class RmlUiRenderInterface;
    class Scene;

    class IGN_API GameUISystem : public Subsystem
    {
    public:
        virtual void Init() override;
        virtual void Shutdown() override;

        static void SetSceneContext(Scene *scene);
        static bool IsMouseOverUI(float mouseX, float mouseY);
        static void HandleMouseMotion(float mouseX, float mouseY);
        static const std::string &GetHoveredItemName();

        // RmlUi lifecycle & access
        static bool IsRmlInitialized();
        static RmlUiRenderInterface *GetRenderInterface();
        static std::recursive_mutex &GetRmlMutex();
        static void RegisterPrimaryContext(Rml::Context *context);
        static bool ProcessSDLEvent(SDL_Event &event);

        // Hot-reload / live-update (.rml / .rcss)
        static void WatchProjectDirectory(const std::filesystem::path &directory);
        static void WatchFile(const std::filesystem::path &filePath);
        static void ClearWatches();
        static void TriggerHotReload();
        static uint64_t GetHotReloadGeneration();
        static void SetHotReloadEnabled(bool enabled);
        static bool IsHotReloadEnabled();
    };
}

#endif
