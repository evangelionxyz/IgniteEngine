// Copyright (c) 2026 Evangelion Manuhutu

#include "ignite_pch.hpp"

#include "game_ui_system.hpp"
#include "rmlui_nri_backend.hpp"

#include "ignite/asset/asset_manager.hpp"
#include "ignite/core/application.hpp"
#include "ignite/core/file_watcher.hpp"
#include "ignite/core/input/input_system.hpp"
#include "ignite/core/log.hpp"
#include "ignite/graphics/ui/widget_canvas.hpp"
#include "ignite/graphics/ui/widget_container.hpp"
#include "ignite/graphics/window.hpp"
#include "ignite/project/project.hpp"
#include "ignite/scene/scene.hpp"
#include "ignite/scripting/lua/lua_engine.hpp"

#include <RmlUi/Core/Context.h>
#include <RmlUi/Core/Core.h>
#include <RmlUi/Core/Element.h>
#include <RmlUi/Debugger.h>
#include <RmlUi/Lua/Lua.h>
#include <RmlUi_Platform_SDL.h>

#include <algorithm>
#include <atomic>
#include <memory>
#include <unordered_set>
#include <vector>

namespace ignite
{
    struct GameUISystemData
    {
        Scene *scene = nullptr;
        Project *project = nullptr;
        std::string hoveredItemName;

        bool rmlInitialized = false;
        bool rmlLuaInitialized = false;
        bool debuggerInitialized = false;
        Rml::Context *debuggerContext = nullptr;
        std::recursive_mutex rmlMutex;
        std::unique_ptr<RmlUiRenderInterface> renderInterface;
        std::unique_ptr<RmlUiSystemInterface> systemInterface;
        std::unique_ptr<RmlUiFileInterface> fileInterface;
        Rml::Context *primaryContext = nullptr;

        uint32_t primaryViewportWidth = 1;
        uint32_t primaryViewportHeight = 1;
        uint32_t primaryContextWidth = 1;
        uint32_t primaryContextHeight = 1;
        bool primaryPointerHovered = false;
        float primaryMappedMouseX = 0.0f;
        float primaryMappedMouseY = 0.0f;

        std::atomic<uint64_t> hotReloadGeneration{ 0 };
        std::atomic<bool> hotReloadEnabled{ true };
        FileWatchToken projectDirWatchToken = kInvalidFileWatchToken;
        std::filesystem::path watchedProjectDir;
        std::vector<FileWatchToken> fileWatchTokens;
        std::unordered_set<std::string> watchedFileKeys;
    };

    GameUISystemData s_GameUIData;

    namespace
    {
        static bool HitTestRecursive(IWidgetItem *item, float mx, float my, std::string *outHitName)
        {
            if (!item || !item->IsVisible())
                return false;

            for (auto it = item->children.rbegin(); it != item->children.rend(); ++it)
            {
                if (HitTestRecursive(it->get(), mx, my, outHitName))
                {
                    return true;
                }
            }

            if (item->GetWidgetType() == WidgetType::Button ||
                item->GetWidgetType() == WidgetType::Label ||
                item->GetWidgetType() == WidgetType::Image)
            {
                if (item->HitTest(static_cast<int>(mx), static_cast<int>(my)))
                {
                    if (outHitName)
                        *outHitName = item->name;
                    return true;
                }
            }

            return false;
        }

        static bool CheckCanvasRecursive(const Ref<WidgetCanvas> &canvas, float mx, float my, Project *project, std::string *outHitName)
        {
            if (!canvas || !canvas->IsEnabled())
                return false;

            if (project)
            {
                const auto &children = canvas->GetChildWidgets();
                for (auto it = children.rbegin(); it != children.rend(); ++it)
                {
                    const WidgetChildEntry &child = *it;
                    if (!child.enabled || child.handle == AssetHandle(0))
                        continue;

                    Ref<WidgetCanvas> childCanvas = AssetManager::GetInstance()->GetAsset<WidgetCanvas>(child.handle);
                    if (childCanvas && CheckCanvasRecursive(childCanvas, mx, my, project, outHitName))
                    {
                        return true;
                    }
                    if (child.blockWidgetsBelow)
                        return false;
                }
            }

            WidgetContainer *root = canvas->GetRoot();
            if (root && HitTestRecursive(root, mx, my, outHitName))
            {
                return true;
            }

            return false;
        }

        static bool IsRmlElementInteractive(Rml::Element *el)
        {
            if (!el)
                return false;

            const Rml::String &tag = el->GetTagName();
            if (tag == "body" || tag == "#root")
                return false;

            return true;
        }

        static int GetCurrentRmlKeyModifiers()
        {
            const SDL_Keymod sdlMod = SDL_GetModState();
            int mods = 0;
            if (sdlMod & SDL_KMOD_CTRL)  mods |= Rml::Input::KM_CTRL;
            if (sdlMod & SDL_KMOD_SHIFT) mods |= Rml::Input::KM_SHIFT;
            if (sdlMod & SDL_KMOD_ALT)   mods |= Rml::Input::KM_ALT;
            if (sdlMod & SDL_KMOD_GUI)   mods |= Rml::Input::KM_META;
            if (sdlMod & SDL_KMOD_CAPS)  mods |= Rml::Input::KM_CAPSLOCK;
            if (sdlMod & SDL_KMOD_NUM)   mods |= Rml::Input::KM_NUMLOCK;
            return mods;
        }

        static int MapSdlMouseButtonToRml(uint8_t sdlButton)
        {
            switch (sdlButton)
            {
            case SDL_BUTTON_LEFT:   return 0;
            case SDL_BUTTON_RIGHT:  return 1;
            case SDL_BUTTON_MIDDLE: return 2;
            default:                return static_cast<int>(sdlButton) - 1;
            }
        }

        static void MapViewportCoordsToPrimaryContext(float vpX, float vpY, float &outCtxX, float &outCtxY)
        {
            const float vpW = static_cast<float>(std::max(1u, s_GameUIData.primaryViewportWidth));
            const float vpH = static_cast<float>(std::max(1u, s_GameUIData.primaryViewportHeight));
            const float ctxW = static_cast<float>(std::max(1u, s_GameUIData.primaryContextWidth));
            const float ctxH = static_cast<float>(std::max(1u, s_GameUIData.primaryContextHeight));
            outCtxX = vpX * ctxW / vpW;
            outCtxY = vpY * ctxH / vpH;
        }

        static void LoadDefaultRmlFonts()
        {
            const char *kFontCandidates[] = {
                "resources/fonts/Geist-Regular.ttf",
                "resources/fonts/Geist-Medium.ttf",
                "resources/fonts/Geist-SemiBold.ttf",
                "resources/fonts/Geist-Bold.ttf",
                "resources/fonts/GeistMono-Regular.ttf",
                "resources/fonts/segoeui.ttf",
            };

            bool fallbackAssigned = false;
            std::error_code ec;
            for (const char *relPath : kFontCandidates)
            {
                const std::filesystem::path resolved = RmlUiFileInterface::ResolvePath(relPath);
                if (!resolved.empty() && std::filesystem::exists(resolved, ec))
                {
                    const bool isFallback = !fallbackAssigned;
                    if (Rml::LoadFontFace(resolved.string(), isFallback))
                    {
                        fallbackAssigned = true;
                    }
                }
            }
        }
    }

    void GameUISystem::Init()
    {
        std::lock_guard<std::recursive_mutex> lock(s_GameUIData.rmlMutex);
        if (s_GameUIData.rmlInitialized)
            return;

        s_GameUIData.fileInterface = std::make_unique<RmlUiFileInterface>();
        s_GameUIData.systemInterface = std::make_unique<RmlUiSystemInterface>();
        s_GameUIData.renderInterface = std::make_unique<RmlUiRenderInterface>();

        Rml::SetFileInterface(s_GameUIData.fileInterface.get());
        Rml::SetSystemInterface(s_GameUIData.systemInterface.get());
        Rml::SetRenderInterface(s_GameUIData.renderInterface.get());

        if (!Rml::Initialise())
        {
            LOG_ERROR("[GameUISystem] Failed to initialize RmlUi");
            s_GameUIData.renderInterface.reset();
            s_GameUIData.systemInterface.reset();
            s_GameUIData.fileInterface.reset();
            return;
        }

        LoadDefaultRmlFonts();

        if (lua::LuaEngine::IsInitialized())
        {
            if (lua_State *L = lua::LuaEngine::GetState())
            {
                Rml::Lua::Options opts;
                opts.replace_print = false;
                Rml::Lua::Initialise(L, opts);
                s_GameUIData.rmlLuaInitialized = true;
                LOG_INFO("[GameUISystem] RmlUi Lua plugin initialized on shared LuaEngine VM");
            }
        }

        s_GameUIData.rmlInitialized = true;
        LOG_INFO("[GameUISystem] RmlUi initialized");
    }

    void GameUISystem::Shutdown()
    {
        ClearWatches();

        {
            std::lock_guard<std::recursive_mutex> lock(s_GameUIData.rmlMutex);
            s_GameUIData.primaryContext = nullptr;
            s_GameUIData.rmlLuaInitialized = false;

            if (s_GameUIData.rmlInitialized)
            {
                if (s_GameUIData.debuggerInitialized)
                {
                    Rml::Debugger::Shutdown();
                    s_GameUIData.debuggerInitialized = false;
                    s_GameUIData.debuggerContext = nullptr;
                }
                Rml::Shutdown();
                s_GameUIData.rmlInitialized = false;
            }

            RmlUiRenderInterface::ClearCache();
            s_GameUIData.renderInterface.reset();
            s_GameUIData.systemInterface.reset();
            s_GameUIData.fileInterface.reset();
        }

        s_GameUIData.scene = nullptr;
        s_GameUIData.project = nullptr;
        s_GameUIData.hoveredItemName.clear();
    }

    void GameUISystem::SetSceneContext(Scene *scene)
    {
        s_GameUIData.scene = scene;
        s_GameUIData.hoveredItemName.clear();
        lua::LuaEngine::SetActiveScene(scene);

        Project *project = scene ? scene->GetProject() : Project::GetActive().get();
        if (project != s_GameUIData.project)
        {
            s_GameUIData.project = project;
            if (project)
            {
                WatchProjectDirectory(project->GetAssetDirectory());
            }
            else if (s_GameUIData.projectDirWatchToken != kInvalidFileWatchToken)
            {
                FileWatcher::Unwatch(s_GameUIData.projectDirWatchToken);
                s_GameUIData.projectDirWatchToken = kInvalidFileWatchToken;
                s_GameUIData.watchedProjectDir.clear();
            }
        }
    }

    bool GameUISystem::IsMouseOverUI(float mouseX, float mouseY)
    {
        if (InputSystem::GetCursorMode() == CursorMode::Disabled)
            return false;

        if (s_GameUIData.rmlInitialized && s_GameUIData.primaryContext)
        {
            std::lock_guard<std::recursive_mutex> lock(s_GameUIData.rmlMutex);
            if (s_GameUIData.primaryContext)
            {
                float ctxX = mouseX;
                float ctxY = mouseY;
                MapViewportCoordsToPrimaryContext(mouseX, mouseY, ctxX, ctxY);
                s_GameUIData.primaryContext->ProcessMouseMove(static_cast<int>(ctxX), static_cast<int>(ctxY), GetCurrentRmlKeyModifiers());
                if (IsRmlElementInteractive(s_GameUIData.primaryContext->GetHoverElement()))
                {
                    return true;
                }
            }
        }

        if (!s_GameUIData.scene)
            return false;

        Ref<WidgetCanvas> rootWidget = s_GameUIData.scene->GetRootWidget();
        if (!rootWidget)
            return false;

        Project *project = s_GameUIData.scene->GetProject();
        return CheckCanvasRecursive(rootWidget, mouseX, mouseY, project, nullptr);
    }

    void GameUISystem::HandleMouseMotion(float mouseX, float mouseY)
    {
        s_GameUIData.hoveredItemName.clear();

        if (InputSystem::GetCursorMode() == CursorMode::Disabled)
            return;

        if (s_GameUIData.rmlInitialized && s_GameUIData.primaryContext)
        {
            std::lock_guard<std::recursive_mutex> lock(s_GameUIData.rmlMutex);
            if (s_GameUIData.primaryContext)
            {
                float ctxX = mouseX;
                float ctxY = mouseY;
                MapViewportCoordsToPrimaryContext(mouseX, mouseY, ctxX, ctxY);
                s_GameUIData.primaryContext->ProcessMouseMove(static_cast<int>(ctxX), static_cast<int>(ctxY), GetCurrentRmlKeyModifiers());
                Rml::Element *hovered = s_GameUIData.primaryContext->GetHoverElement();
                if (IsRmlElementInteractive(hovered))
                {
                    s_GameUIData.hoveredItemName = hovered->GetId().empty() ? hovered->GetTagName() : hovered->GetId();
                    return;
                }
            }
        }

        if (!s_GameUIData.scene)
            return;

        Ref<WidgetCanvas> rootWidget = s_GameUIData.scene->GetRootWidget();
        if (!rootWidget)
            return;

        Project *project = s_GameUIData.scene->GetProject();
        CheckCanvasRecursive(rootWidget, mouseX, mouseY, project, &s_GameUIData.hoveredItemName);
    }

    const std::string &GameUISystem::GetHoveredItemName()
    {
        return s_GameUIData.hoveredItemName;
    }

    bool GameUISystem::IsRmlInitialized()
    {
        return s_GameUIData.rmlInitialized;
    }

    RmlUiRenderInterface *GameUISystem::GetRenderInterface()
    {
        return s_GameUIData.renderInterface.get();
    }

    std::recursive_mutex &GameUISystem::GetRmlMutex()
    {
        return s_GameUIData.rmlMutex;
    }

    void GameUISystem::RegisterPrimaryContext(Rml::Context *context)
    {
        std::lock_guard<std::recursive_mutex> lock(s_GameUIData.rmlMutex);
        s_GameUIData.primaryContext = context;
    }

    void GameUISystem::OnContextDestroyed(Rml::Context *context)
    {
        std::lock_guard<std::recursive_mutex> lock(s_GameUIData.rmlMutex);
        if (s_GameUIData.debuggerInitialized && s_GameUIData.debuggerContext == context)
        {
            Rml::Debugger::Shutdown();
            s_GameUIData.debuggerInitialized = false;
            s_GameUIData.debuggerContext = nullptr;
        }
        if (s_GameUIData.primaryContext == context)
        {
            s_GameUIData.primaryContext = nullptr;
        }
    }

    Rml::Context *GameUISystem::GetPrimaryContext()
    {
        return s_GameUIData.primaryContext;
    }

    void GameUISystem::UpdatePrimaryPointerTransform(
        uint32_t viewportWidth,
        uint32_t viewportHeight,
        uint32_t contextWidth,
        uint32_t contextHeight,
        bool hovered,
        float mappedX,
        float mappedY)
    {
        std::lock_guard<std::recursive_mutex> lock(s_GameUIData.rmlMutex);
        s_GameUIData.primaryViewportWidth = std::max(1u, viewportWidth);
        s_GameUIData.primaryViewportHeight = std::max(1u, viewportHeight);
        s_GameUIData.primaryContextWidth = std::max(1u, contextWidth);
        s_GameUIData.primaryContextHeight = std::max(1u, contextHeight);
        s_GameUIData.primaryPointerHovered = hovered;
        s_GameUIData.primaryMappedMouseX = mappedX;
        s_GameUIData.primaryMappedMouseY = mappedY;
    }

    void GameUISystem::ProcessViewportMouseMove(float viewportX, float viewportY, bool hovered)
    {
        if (!s_GameUIData.rmlInitialized || !s_GameUIData.primaryContext)
            return;

        if (InputSystem::GetCursorMode() == CursorMode::Disabled)
            return;

        std::lock_guard<std::recursive_mutex> lock(s_GameUIData.rmlMutex);
        if (!s_GameUIData.primaryContext)
            return;

        s_GameUIData.primaryPointerHovered = hovered;
        if (!hovered)
        {
            s_GameUIData.primaryContext->ProcessMouseLeave();
            return;
        }

        float ctxX = viewportX;
        float ctxY = viewportY;
        MapViewportCoordsToPrimaryContext(viewportX, viewportY, ctxX, ctxY);
        s_GameUIData.primaryMappedMouseX = ctxX;
        s_GameUIData.primaryMappedMouseY = ctxY;
        s_GameUIData.primaryContext->ProcessMouseMove(static_cast<int>(ctxX), static_cast<int>(ctxY), GetCurrentRmlKeyModifiers());
    }

    bool GameUISystem::ProcessViewportMouseButton(int rmlButtonIndex, bool down)
    {
        if (!s_GameUIData.rmlInitialized || !s_GameUIData.primaryContext)
            return false;

        if (InputSystem::GetCursorMode() == CursorMode::Disabled || !s_GameUIData.primaryPointerHovered)
            return false;

        std::lock_guard<std::recursive_mutex> lock(s_GameUIData.rmlMutex);
        if (!s_GameUIData.primaryContext)
            return false;

        const int mods = GetCurrentRmlKeyModifiers();
        s_GameUIData.primaryContext->ProcessMouseMove(
            static_cast<int>(s_GameUIData.primaryMappedMouseX),
            static_cast<int>(s_GameUIData.primaryMappedMouseY),
            mods);

        if (down)
        {
            return !s_GameUIData.primaryContext->ProcessMouseButtonDown(rmlButtonIndex, mods);
        }
        return !s_GameUIData.primaryContext->ProcessMouseButtonUp(rmlButtonIndex, mods);
    }

    bool GameUISystem::ProcessViewportMouseWheel(float wheelX, float wheelY)
    {
        if (!s_GameUIData.rmlInitialized || !s_GameUIData.primaryContext)
            return false;

        if (InputSystem::GetCursorMode() == CursorMode::Disabled || !s_GameUIData.primaryPointerHovered)
            return false;

        std::lock_guard<std::recursive_mutex> lock(s_GameUIData.rmlMutex);
        if (!s_GameUIData.primaryContext)
            return false;

        return !s_GameUIData.primaryContext->ProcessMouseWheel(Rml::Vector2f(-wheelX, -wheelY), GetCurrentRmlKeyModifiers());
    }

    bool GameUISystem::ProcessSDLEvent(SDL_Event &event)
    {
        if (!s_GameUIData.rmlInitialized || !s_GameUIData.primaryContext)
            return false;

        if (event.type == SDL_EVENT_KEY_DOWN && event.key.key == SDLK_F8 && (event.key.mod & SDL_KMOD_SHIFT))
        {
            ToggleDebugger();
            return true;
        }

        if (InputSystem::GetCursorMode() == CursorMode::Disabled)
            return false;

        // Pointer coordinates in IgniteEngine are viewport-mapped by SceneRenderer / RuntimeLayer.
        // Do not let raw window coordinates overwrite viewport-mapped hover state.
        switch (event.type)
        {
        case SDL_EVENT_MOUSE_MOTION:
            return false;
        case SDL_EVENT_MOUSE_BUTTON_DOWN:
            return ProcessViewportMouseButton(MapSdlMouseButtonToRml(event.button.button), true);
        case SDL_EVENT_MOUSE_BUTTON_UP:
            return ProcessViewportMouseButton(MapSdlMouseButtonToRml(event.button.button), false);
        case SDL_EVENT_MOUSE_WHEEL:
            return ProcessViewportMouseWheel(event.wheel.x, event.wheel.y);
        default:
            break;
        }

        Application *app = Application::GetInstance();
        Window *window = app ? app->GetWindow() : nullptr;
        SDL_Window *sdlWindow = window ? window->GetWindowHandle() : nullptr;
        if (!sdlWindow)
            return false;

        std::lock_guard<std::recursive_mutex> lock(s_GameUIData.rmlMutex);
        if (!s_GameUIData.primaryContext)
            return false;

        return !RmlSDL::InputEventHandler(s_GameUIData.primaryContext, sdlWindow, event);
    }

    void GameUISystem::SetDebuggerContext(Rml::Context *context)
    {
        if (!s_GameUIData.rmlInitialized || !context)
            return;

        std::lock_guard<std::recursive_mutex> lock(s_GameUIData.rmlMutex);
        s_GameUIData.debuggerContext = context;
        if (s_GameUIData.debuggerInitialized)
        {
            Rml::Debugger::SetContext(context);
        }
    }

    void GameUISystem::SetDebuggerVisible(bool visible)
    {
        if (!s_GameUIData.rmlInitialized)
            return;

        std::lock_guard<std::recursive_mutex> lock(s_GameUIData.rmlMutex);
        if (!s_GameUIData.debuggerInitialized)
        {
            Rml::Context *target = s_GameUIData.debuggerContext ? s_GameUIData.debuggerContext : s_GameUIData.primaryContext;
            if (!visible || !target)
                return;
            s_GameUIData.debuggerInitialized = Rml::Debugger::Initialise(target);
            s_GameUIData.debuggerContext = target;
            if (!s_GameUIData.debuggerInitialized)
                return;
        }
        Rml::Debugger::SetVisible(visible);
    }

    bool GameUISystem::IsDebuggerVisible()
    {
        if (!s_GameUIData.rmlInitialized || !s_GameUIData.debuggerInitialized)
            return false;

        std::lock_guard<std::recursive_mutex> lock(s_GameUIData.rmlMutex);
        return Rml::Debugger::IsVisible();
    }

    void GameUISystem::ToggleDebugger()
    {
        SetDebuggerVisible(!IsDebuggerVisible());
    }

    void GameUISystem::WatchProjectDirectory(const std::filesystem::path &directory)
    {
        if (directory.empty())
            return;

        std::error_code ec;
        if (!std::filesystem::exists(directory, ec) || !std::filesystem::is_directory(directory, ec))
            return;

        std::filesystem::path canonical = std::filesystem::weakly_canonical(directory, ec);
        if (canonical.empty())
            canonical = directory;

        if (s_GameUIData.projectDirWatchToken != kInvalidFileWatchToken && s_GameUIData.watchedProjectDir == canonical)
            return;

        if (s_GameUIData.projectDirWatchToken != kInvalidFileWatchToken)
        {
            FileWatcher::Unwatch(s_GameUIData.projectDirWatchToken);
            s_GameUIData.projectDirWatchToken = kInvalidFileWatchToken;
        }

        s_GameUIData.watchedProjectDir = canonical;
        s_GameUIData.projectDirWatchToken = FileWatcher::WatchDirectory(
            canonical,
            [](const FileChangeEvent &e)
            {
                if (!s_GameUIData.hotReloadEnabled.load(std::memory_order_relaxed))
                    return;

                LOG_INFO("[GameUISystem] Hot-reloading RmlUi asset: {}", e.path.string());
                s_GameUIData.hotReloadGeneration.fetch_add(1, std::memory_order_release);
            },
            { ".rml", ".rcss" });
    }

    void GameUISystem::WatchFile(const std::filesystem::path &filePath)
    {
        if (filePath.empty())
            return;

        std::error_code ec;
        std::filesystem::path resolved = RmlUiFileInterface::ResolvePath(filePath.string());
        if (resolved.empty() || !std::filesystem::exists(resolved, ec))
            return;

        const std::string key = resolved.lexically_normal().string();
        if (s_GameUIData.watchedFileKeys.contains(key))
            return;

        FileWatchToken token = FileWatcher::WatchFile(resolved, [](const FileChangeEvent &e)
        {
            if (!s_GameUIData.hotReloadEnabled.load(std::memory_order_relaxed))
                return;

            LOG_INFO("[GameUISystem] Hot-reloading RmlUi file: {}", e.path.string());
            s_GameUIData.hotReloadGeneration.fetch_add(1, std::memory_order_release);
        });

        if (token != kInvalidFileWatchToken)
        {
            s_GameUIData.watchedFileKeys.insert(key);
            s_GameUIData.fileWatchTokens.push_back(token);
        }
    }

    void GameUISystem::ClearWatches()
    {
        if (s_GameUIData.projectDirWatchToken != kInvalidFileWatchToken)
        {
            FileWatcher::Unwatch(s_GameUIData.projectDirWatchToken);
            s_GameUIData.projectDirWatchToken = kInvalidFileWatchToken;
        }
        s_GameUIData.watchedProjectDir.clear();

        for (FileWatchToken token : s_GameUIData.fileWatchTokens)
        {
            FileWatcher::Unwatch(token);
        }
        s_GameUIData.fileWatchTokens.clear();
        s_GameUIData.watchedFileKeys.clear();
    }

    void GameUISystem::TriggerHotReload()
    {
        s_GameUIData.hotReloadGeneration.fetch_add(1, std::memory_order_release);
    }

    uint64_t GameUISystem::GetHotReloadGeneration()
    {
        return s_GameUIData.hotReloadGeneration.load(std::memory_order_acquire);
    }

    void GameUISystem::SetHotReloadEnabled(bool enabled)
    {
        s_GameUIData.hotReloadEnabled.store(enabled, std::memory_order_relaxed);
    }

    bool GameUISystem::IsHotReloadEnabled()
    {
        return s_GameUIData.hotReloadEnabled.load(std::memory_order_relaxed);
    }
}
