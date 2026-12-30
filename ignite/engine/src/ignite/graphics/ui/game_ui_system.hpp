// Copyright (c) 2026 Evangelion Manuhutu
#pragma once
#ifndef IGN_GAME_UI_SYSTEM_HPP
#define IGN_GAME_UI_SYSTEM_HPP

#include "ignite/core/subsystem.hpp"

#include <SDL3/SDL_events.h>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <mutex>
#include <string>
#include <vector>

namespace Rml
{
    class Context;
    class Variant;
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
        static bool HasActiveSystemInterface();
        static RmlUiRenderInterface *GetRenderInterface();
        static std::recursive_mutex &GetRmlMutex();
        static void RegisterPrimaryContext(Rml::Context *context);
        static Rml::Context *GetPrimaryContext();
        static void OnContextDestroyed(Rml::Context *context);

        // Viewport-mapped pointer, keyboard, gamepad & SDL input
        static void UpdatePrimaryPointerTransform(
            uint32_t viewportWidth,
            uint32_t viewportHeight,
            uint32_t contextWidth,
            uint32_t contextHeight,
            bool hovered,
            float mappedX,
            float mappedY);
        static void ProcessViewportMouseMove(float viewportX, float viewportY, bool hovered);
        static bool ProcessViewportMouseButton(int rmlButtonIndex, bool down);
        static bool ProcessViewportMouseButton(int rmlButtonIndex, bool down, float viewportX, float viewportY);
        static bool ProcessViewportMouseWheel(float wheelX, float wheelY);
        static bool ProcessKeyEvent(int sdlKeycode, bool isDown, uint16_t sdlMod);
        static bool ProcessGamepadNav(int navAction);
        static bool IsTextInputFocused();
        static bool ProcessSDLEvent(SDL_Event &event);

        // RmlUi declarative data binding models
        static bool CreateDataModel(const std::string &modelName);
        static void RemoveDataModel(const std::string &modelName);
        static void ClearAllDataModels();
        static void SetDataModelString(const std::string &modelName, const std::string &key, const std::string &value);
        static void SetDataModelInt(const std::string &modelName, const std::string &key, int64_t value);
        static void SetDataModelFloat(const std::string &modelName, const std::string &key, double value);
        static void SetDataModelBool(const std::string &modelName, const std::string &key, bool value);
        static void SetDataModelStringList(const std::string &modelName, const std::string &key, const std::vector<std::string> &items);
        static bool GetDataModelVariant(const std::string &modelName, const std::string &key, Rml::Variant &outValue);
        static void SetDataModelEventCallback(const std::string &modelName, const std::string &eventName, std::function<void(const std::vector<std::string> &)> callback);

        // Managed (C#) UI DataModel event queue & element manipulation
        struct ManagedDataModelEvent
        {
            std::string modelName;
            std::string eventName;
            std::string argsCsv;
        };
        static void BindManagedDataModelEvent(const std::string &modelName, const std::string &eventName);
        static uint32_t DrainManagedDataModelEvents(ManagedDataModelEvent *outEvents, uint32_t maxCount);
        static bool SetElementText(const std::string &elementId, const std::string &text);
        static bool SetElementStyle(const std::string &elementId, const std::string &property, const std::string &value);
        static bool SetElementClass(const std::string &elementId, const std::string &className, bool active);
        static bool SetElementAttribute(const std::string &elementId, const std::string &attr, const std::string &value);
        static bool FocusElement(const std::string &elementId);
        static bool ClickElement(const std::string &elementId);
        static std::string GetFocusedElementId();
        static bool HasElementClass(const std::string &elementId, const std::string &className);
        static std::string GetElementAttribute(const std::string &elementId, const std::string &attr);
        static bool GetDataModelBool(const std::string &modelName, const std::string &key, bool &outValue);
        static bool GetDataModelFloat(const std::string &modelName, const std::string &key, double &outValue);
        static std::string GetLastTriggeredSfx();
        static void ClearLastTriggeredSfx();

        // RmlUi Debugger
        static void SetDebuggerContext(Rml::Context *context);
        static void SetDebuggerVisible(bool visible);
        static bool IsDebuggerVisible();
        static void ToggleDebugger();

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
