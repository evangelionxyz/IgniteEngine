// Copyright (c) 2026 Evangelion Manuhutu

#include "ignite_pch.hpp"

#include "game_ui_system.hpp"
#include "rmlui_nri_backend.hpp"
#include "ui_data_model.hpp"

#include "ignite/asset/asset_manager.hpp"
#include "ignite/audio/fmod_audio.hpp"
#include "ignite/audio/fmod_sound.hpp"
#include "ignite/audio/sound_cue.hpp"
#include "ignite/core/application.hpp"
#include "ignite/core/file_watcher.hpp"
#include "ignite/core/input/input_system.hpp"
#include "ignite/core/log.hpp"
#include "ignite/graphics/ui/widget_canvas.hpp"
#include "ignite/graphics/window.hpp"
#include "ignite/project/project.hpp"
#include "ignite/scene/scene.hpp"
#include "ignite/scripting/lua/lua_engine.hpp"

#include <RmlUi/Core/Box.h>
#include <RmlUi/Core/Context.h>
#include <RmlUi/Core/Core.h>
#include <RmlUi/Core/Element.h>
#include <RmlUi/Core/ElementDocument.h>
#include <RmlUi/Core/Event.h>
#include <RmlUi/Core/EventListener.h>
#include <RmlUi/Core/Input.h>
#include <RmlUi/Core/StyleTypes.h>
#include <RmlUi/Core/Variant.h>
#include <RmlUi/Debugger.h>
#include <RmlUi/Lua/Lua.h>
#include <RmlUi_Platform_SDL.h>

#include <algorithm>
#include <atomic>
#include <cctype>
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

        // Ensure RmlUi never retains dangling pointers into this struct even during
        // abnormal or static destruction order teardown.
        ~GameUISystemData()
        {
            if (renderInterface && Rml::GetRenderInterface() == renderInterface.get())
                Rml::SetRenderInterface(nullptr);
            if (systemInterface && Rml::GetSystemInterface() == systemInterface.get())
                Rml::SetSystemInterface(nullptr);
            if (fileInterface && Rml::GetFileInterface() == fileInterface.get())
                Rml::SetFileInterface(nullptr);
        }
    };

    GameUISystemData s_GameUIData;

    namespace
    {
        static UIDataModelManager s_DataModels;
        static std::mutex s_ManagedEventMutex;
        static std::vector<GameUISystem::ManagedDataModelEvent> s_ManagedEventQueue;
        static std::mutex s_LastSfxMutex;
        static std::string s_LastTriggeredSfx;

        static void TriggerUiSfxFromPath(const std::string &sfxSpec)
        {
            if (sfxSpec.empty())
                return;
            {
                std::lock_guard<std::mutex> lock(s_LastSfxMutex);
                s_LastTriggeredSfx = sfxSpec;
            }
            if (auto *am = AssetManager::GetInstance())
            {
                AssetHandle handle = am->GetAssetHandle(std::filesystem::path(sfxSpec));
                if (handle == AssetHandle(0))
                {
                    try { handle = AssetHandle(std::stoull(sfxSpec)); } catch (...) {}
                }
                if (handle != AssetHandle(0))
                {
                    if (auto cue = am->GetAsset<SoundCue>(handle))
                        FmodAudio::PlayOneShot2DCue(cue, 0.0f);
                    else if (auto snd = am->GetAsset<FmodSound>(handle))
                        FmodAudio::PlayOneShot2D(snd, "UI");
                }
            }
        }

        static std::string FindSfxAttribute(Rml::Element *el, const char *attrName)
        {
            int depth = 0;
            for (Rml::Element *cur = el; cur && depth < 5; cur = cur->GetParentNode(), ++depth)
            {
                const Rml::String val = cur->GetAttribute<Rml::String>(attrName, "");
                if (!val.empty())
                    return std::string(val.c_str(), val.size());
            }
            return {};
        }

        class RmlUiSfxEventListener final : public Rml::EventListener
        {
        public:
            void ProcessEvent(Rml::Event &ev) override
            {
                Rml::Element *target = ev.GetTargetElement();
                if (!target)
                    return;
                const Rml::EventId id = ev.GetId();
                if (id == Rml::EventId::Mouseover || id == Rml::EventId::Focus)
                {
                    const std::string sfx = FindSfxAttribute(target, "data-sfx-hover");
                    if (!sfx.empty())
                        TriggerUiSfxFromPath(sfx);
                }
                else if (id == Rml::EventId::Click)
                {
                    const std::string sfx = FindSfxAttribute(target, "data-sfx-click");
                    if (!sfx.empty())
                        TriggerUiSfxFromPath(sfx);
                }
                else if (id == Rml::EventId::Keydown)
                {
                    const int keyId = ev.GetParameter<int>("key_identifier", static_cast<int>(Rml::Input::KI_UNKNOWN));
                    if (keyId == static_cast<int>(Rml::Input::KI_ESCAPE))
                    {
                        const std::string sfx = FindSfxAttribute(target, "data-sfx-back");
                        if (!sfx.empty())
                            TriggerUiSfxFromPath(sfx);
                    }
                }
            }
        };

        static RmlUiSfxEventListener s_GlobalSfxListener;

        static bool IsElementFocusableForSpatialNav(Rml::Element *el)
        {
            if (!el || !el->IsVisible())
                return false;
            const Rml::String &tag = el->GetTagName();
            if (tag == "button" || tag == "input" || tag == "select" || tag == "textarea" || tag == "a" || tag == "option")
                return !el->HasAttribute("disabled");
            if (el->HasAttribute("data-focusable") || el->HasAttribute("tab-index"))
                return !el->HasAttribute("disabled");
            return false;
        }

        static void CollectFocusableElements(Rml::Element *root, std::vector<Rml::Element *> &out)
        {
            if (!root)
                return;
            if (IsElementFocusableForSpatialNav(root))
                out.push_back(root);
            const int n = root->GetNumChildren();
            for (int i = 0; i < n; ++i)
                CollectFocusableElements(root->GetChild(i), out);
        }

        static void PublishFocusRectToDataModel(Rml::Element *el)
        {
            if (!el)
            {
                s_DataModels.SetBool("ui", "focus_visible", false);
                return;
            }
            const Rml::Vector2f pos = el->GetAbsoluteOffset(Rml::BoxArea::Border);
            const Rml::Vector2f sz = el->GetBox().GetSize(Rml::BoxArea::Border);
            s_DataModels.SetFloat("ui", "focus_x", static_cast<double>(pos.x));
            s_DataModels.SetFloat("ui", "focus_y", static_cast<double>(pos.y));
            s_DataModels.SetFloat("ui", "focus_w", static_cast<double>(sz.x));
            s_DataModels.SetFloat("ui", "focus_h", static_cast<double>(sz.y));
            s_DataModels.SetBool("ui", "focus_visible", sz.x > 0.0f && sz.y > 0.0f);
        }

        static Rml::Element *FindElementInPrimaryContext(const std::string &elementId)
        {
            if (!s_GameUIData.primaryContext || elementId.empty())
                return nullptr;
            const int numDocs = s_GameUIData.primaryContext->GetNumDocuments();
            for (int i = numDocs - 1; i >= 0; --i)
            {
                if (Rml::ElementDocument *doc = s_GameUIData.primaryContext->GetDocument(i))
                {
                    if (Rml::Element *el = doc->GetElementById(elementId))
                        return el;
                }
            }
            return nullptr;
        }

        static bool IsRmlElementInteractive(Rml::Element *el)
        {
            if (!el)
                return false;

            if (const Rml::Property *pe = el->GetProperty(Rml::PropertyId::PointerEvents);
                pe && pe->ToString() == "none")
            {
                return false;
            }

            for (Rml::Element *cur = el; cur != nullptr; cur = cur->GetParentNode())
            {
                const Rml::String &tag = cur->GetTagName();
                if (tag == "body" || tag == "html" || tag == "rml" || tag == "#root" || tag == "#document")
                    break;

                if (const Rml::Property *pe = cur->GetProperty(Rml::PropertyId::PointerEvents);
                    pe && pe->ToString() == "none")
                {
                    return false;
                }

                if (tag == "button" || tag == "input" || tag == "select" || tag == "textarea" ||
                    tag == "a" || tag == "option" || tag == "tab" || tag == "scrollbar" ||
                    tag == "slider" || tag == "progress" || tag == "dataselect" || tag == "handle")
                {
                    return true;
                }

                if (const Rml::Property *curProp = cur->GetProperty(Rml::PropertyId::Cursor))
                {
                    const Rml::String cursor = curProp->ToString();
                    if (cursor == "pointer" || cursor == "text")
                        return true;
                }

                if (cur->HasAttribute("onclick") || cur->HasAttribute("data-event-click") || cur->HasAttribute("data-event-mousedown"))
                    return true;

                if (cur->GetId().find("rml-debugger") != Rml::String::npos)
                    return true;

                if (Rml::ElementDocument *doc = cur->GetOwnerDocument())
                {
                    if (doc->GetTitle().find("Debugger") != Rml::String::npos)
                        return true;
                }
            }

            return false;
        }

        static int ConvertSdlModToRml(uint16_t sdlMod)
        {
            int mods = 0;
            if (sdlMod & SDL_KMOD_CTRL)  mods |= Rml::Input::KM_CTRL;
            if (sdlMod & SDL_KMOD_SHIFT) mods |= Rml::Input::KM_SHIFT;
            if (sdlMod & SDL_KMOD_ALT)   mods |= Rml::Input::KM_ALT;
            if (sdlMod & SDL_KMOD_GUI)   mods |= Rml::Input::KM_META;
            if (sdlMod & SDL_KMOD_CAPS)  mods |= Rml::Input::KM_CAPSLOCK;
            if (sdlMod & SDL_KMOD_NUM)   mods |= Rml::Input::KM_NUMLOCK;
            return mods;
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
            Rml::SetRenderInterface(nullptr);
            Rml::SetSystemInterface(nullptr);
            Rml::SetFileInterface(nullptr);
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
            s_DataModels.ClearAll();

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
            if (Rml::GetRenderInterface() == s_GameUIData.renderInterface.get())
                Rml::SetRenderInterface(nullptr);
            if (Rml::GetSystemInterface() == s_GameUIData.systemInterface.get())
                Rml::SetSystemInterface(nullptr);
            if (Rml::GetFileInterface() == s_GameUIData.fileInterface.get())
                Rml::SetFileInterface(nullptr);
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

        return false;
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
                }
            }
        }
    }

    const std::string &GameUISystem::GetHoveredItemName()
    {
        return s_GameUIData.hoveredItemName;
    }

    bool GameUISystem::IsRmlInitialized()
    {
        return s_GameUIData.rmlInitialized;
    }

    bool GameUISystem::HasActiveSystemInterface()
    {
        return Rml::GetSystemInterface() != nullptr;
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
        if (s_GameUIData.primaryContext && s_GameUIData.primaryContext != context)
        {
            if (Rml::Element *oldRoot = s_GameUIData.primaryContext->GetRootElement())
            {
                oldRoot->RemoveEventListener(Rml::EventId::Mouseover, &s_GlobalSfxListener, true);
                oldRoot->RemoveEventListener(Rml::EventId::Focus, &s_GlobalSfxListener, true);
                oldRoot->RemoveEventListener(Rml::EventId::Click, &s_GlobalSfxListener, true);
                oldRoot->RemoveEventListener(Rml::EventId::Keydown, &s_GlobalSfxListener, true);
            }
            if (!context)
            {
                s_DataModels.UnbindContext(s_GameUIData.primaryContext);
            }
        }
        s_GameUIData.primaryContext = context;
        s_DataModels.BindToContext(context);
        if (context)
        {
            if (Rml::Element *root = context->GetRootElement())
            {
                root->AddEventListener(Rml::EventId::Mouseover, &s_GlobalSfxListener, true);
                root->AddEventListener(Rml::EventId::Focus, &s_GlobalSfxListener, true);
                root->AddEventListener(Rml::EventId::Click, &s_GlobalSfxListener, true);
                root->AddEventListener(Rml::EventId::Keydown, &s_GlobalSfxListener, true);
            }
        }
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
        if (context)
        {
            if (Rml::Element *root = context->GetRootElement())
            {
                root->RemoveEventListener(Rml::EventId::Mouseover, &s_GlobalSfxListener, true);
                root->RemoveEventListener(Rml::EventId::Focus, &s_GlobalSfxListener, true);
                root->RemoveEventListener(Rml::EventId::Click, &s_GlobalSfxListener, true);
                root->RemoveEventListener(Rml::EventId::Keydown, &s_GlobalSfxListener, true);
            }
            s_DataModels.UnbindContext(context);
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

        const bool overInteractive = IsRmlElementInteractive(s_GameUIData.primaryContext->GetHoverElement());
        const bool propagated = down
            ? s_GameUIData.primaryContext->ProcessMouseButtonDown(rmlButtonIndex, mods)
            : s_GameUIData.primaryContext->ProcessMouseButtonUp(rmlButtonIndex, mods);
        s_GameUIData.primaryContext->Update();
        return (!propagated) || (overInteractive && rmlButtonIndex == 0);
    }

    bool GameUISystem::ProcessViewportMouseButton(int rmlButtonIndex, bool down, float viewportX, float viewportY)
    {
        if (!s_GameUIData.rmlInitialized || !s_GameUIData.primaryContext)
            return false;

        if (InputSystem::GetCursorMode() == CursorMode::Disabled)
            return false;

        std::lock_guard<std::recursive_mutex> lock(s_GameUIData.rmlMutex);
        if (!s_GameUIData.primaryContext)
            return false;

        float ctxX = viewportX;
        float ctxY = viewportY;
        MapViewportCoordsToPrimaryContext(viewportX, viewportY, ctxX, ctxY);
        s_GameUIData.primaryPointerHovered = true;
        s_GameUIData.primaryMappedMouseX = ctxX;
        s_GameUIData.primaryMappedMouseY = ctxY;

        const int mods = GetCurrentRmlKeyModifiers();
        s_GameUIData.primaryContext->ProcessMouseMove(static_cast<int>(ctxX), static_cast<int>(ctxY), mods);
        const bool overInteractive = IsRmlElementInteractive(s_GameUIData.primaryContext->GetHoverElement());
        const bool propagated = down
            ? s_GameUIData.primaryContext->ProcessMouseButtonDown(rmlButtonIndex, mods)
            : s_GameUIData.primaryContext->ProcessMouseButtonUp(rmlButtonIndex, mods);
        s_GameUIData.primaryContext->Update();
        return (!propagated) || (overInteractive && rmlButtonIndex == 0);
    }

    bool GameUISystem::ProcessKeyEvent(int sdlKeycode, bool isDown, uint16_t sdlMod)
    {
        if (!s_GameUIData.rmlInitialized || !s_GameUIData.primaryContext)
            return false;

        std::lock_guard<std::recursive_mutex> lock(s_GameUIData.rmlMutex);
        if (!s_GameUIData.primaryContext)
            return false;

        const bool isNavKey = (sdlKeycode == SDLK_TAB || sdlKeycode == SDLK_UP || sdlKeycode == SDLK_DOWN ||
            sdlKeycode == SDLK_LEFT || sdlKeycode == SDLK_RIGHT || sdlKeycode == SDLK_RETURN ||
            sdlKeycode == SDLK_KP_ENTER || sdlKeycode == SDLK_ESCAPE || sdlKeycode == SDLK_BACKSPACE ||
            sdlKeycode == SDLK_DELETE || sdlKeycode == SDLK_HOME || sdlKeycode == SDLK_END);

        const bool textFocused = IsTextInputFocused();
        if (!isNavKey && !textFocused)
            return false;

        const Rml::Input::KeyIdentifier rmlKey = RmlSDL::ConvertKey(sdlKeycode);
        const int rmlMods = ConvertSdlModToRml(sdlMod);
        bool consumed = false;
        if (rmlKey != Rml::Input::KI_UNKNOWN)
        {
            const bool propagated = isDown
                ? s_GameUIData.primaryContext->ProcessKeyDown(rmlKey, rmlMods)
                : s_GameUIData.primaryContext->ProcessKeyUp(rmlKey, rmlMods);
            consumed = !propagated;
        }

        if (isDown && textFocused && (sdlMod & (SDL_KMOD_CTRL | SDL_KMOD_ALT | SDL_KMOD_GUI)) == 0 &&
            sdlKeycode >= 32 && sdlKeycode < 127)
        {
            char ch = static_cast<char>(sdlKeycode);
            if ((sdlMod & SDL_KMOD_SHIFT) != 0 && ch >= 'a' && ch <= 'z')
                ch = static_cast<char>(ch - 'a' + 'A');
            s_GameUIData.primaryContext->ProcessTextInput(Rml::String(1, ch));
            consumed = true;
        }
        return consumed;
    }

    bool GameUISystem::ProcessGamepadNav(int navAction)
    {
        if (!s_GameUIData.rmlInitialized || !s_GameUIData.primaryContext)
            return false;

        Rml::Input::KeyIdentifier key = Rml::Input::KI_UNKNOWN;
        switch (navAction)
        {
        case 0: key = Rml::Input::KI_UP; break;
        case 1: key = Rml::Input::KI_DOWN; break;
        case 2: key = Rml::Input::KI_LEFT; break;
        case 3: key = Rml::Input::KI_RIGHT; break;
        case 4: key = Rml::Input::KI_RETURN; break;
        case 5: key = Rml::Input::KI_ESCAPE; break;
        default: return false;
        }

        std::lock_guard<std::recursive_mutex> lock(s_GameUIData.rmlMutex);
        if (!s_GameUIData.primaryContext)
            return false;

        Rml::Element *focusBefore = s_GameUIData.primaryContext->GetFocusElement();
        const bool propagated = s_GameUIData.primaryContext->ProcessKeyDown(key, 0);
        s_GameUIData.primaryContext->ProcessKeyUp(key, 0);
        Rml::Element *focusAfter = s_GameUIData.primaryContext->GetFocusElement();

        // Spatial cone nearest-neighbor fallback for directional gamepad navigation (0..3)
        if (navAction >= 0 && navAction <= 3 && focusAfter == focusBefore)
        {
            glm::vec2 dir(0.0f);
            if (navAction == 0) dir = glm::vec2(0.0f, -1.0f);
            else if (navAction == 1) dir = glm::vec2(0.0f, 1.0f);
            else if (navAction == 2) dir = glm::vec2(-1.0f, 0.0f);
            else if (navAction == 3) dir = glm::vec2(1.0f, 0.0f);

            std::vector<Rml::Element *> candidates;
            const int numDocs = s_GameUIData.primaryContext->GetNumDocuments();
            for (int i = 0; i < numDocs; ++i)
                CollectFocusableElements(s_GameUIData.primaryContext->GetDocument(i), candidates);

            if (!focusBefore)
            {
                if (!candidates.empty())
                {
                    candidates[0]->Focus();
                    candidates[0]->ScrollIntoView(false);
                    PublishFocusRectToDataModel(candidates[0]);
                    return true;
                }
            }
            else
            {
                const Rml::Vector2f p0 = focusBefore->GetAbsoluteOffset(Rml::BoxArea::Border);
                const Rml::Vector2f s0 = focusBefore->GetBox().GetSize(Rml::BoxArea::Border);
                const glm::vec2 c0(p0.x + s0.x * 0.5f, p0.y + s0.y * 0.5f);

                Rml::Element *bestEl = nullptr;
                float bestScore = FLT_MAX;
                for (Rml::Element *cand : candidates)
                {
                    if (cand == focusBefore)
                        continue;
                    const Rml::Vector2f pc = cand->GetAbsoluteOffset(Rml::BoxArea::Border);
                    const Rml::Vector2f sc = cand->GetBox().GetSize(Rml::BoxArea::Border);
                    const glm::vec2 cc(pc.x + sc.x * 0.5f, pc.y + sc.y * 0.5f);
                    const glm::vec2 delta = cc - c0;
                    const float dist = glm::length(delta);
                    if (dist < 1.0f)
                        continue;
                    const float dot = glm::dot(delta / dist, dir);
                    if (dot <= 0.35f)
                        continue;
                    const float along = glm::dot(delta, dir);
                    const float perp = glm::length(delta - dir * along);
                    const float score = along + perp * 2.5f;
                    if (score < bestScore)
                    {
                        bestScore = score;
                        bestEl = cand;
                    }
                }
                if (bestEl)
                {
                    bestEl->Focus();
                    bestEl->ScrollIntoView(false);
                    PublishFocusRectToDataModel(bestEl);
                    return true;
                }
            }
        }

        if (focusAfter != focusBefore)
            PublishFocusRectToDataModel(focusAfter);

        return !propagated;
    }

    bool GameUISystem::IsTextInputFocused()
    {
        if (!s_GameUIData.rmlInitialized || !s_GameUIData.primaryContext)
            return false;

        std::lock_guard<std::recursive_mutex> lock(s_GameUIData.rmlMutex);
        Rml::Element *focus = s_GameUIData.primaryContext ? s_GameUIData.primaryContext->GetFocusElement() : nullptr;
        if (!focus)
            return false;

        const Rml::String &tag = focus->GetTagName();
        return tag == "input" || tag == "textarea";
    }

    bool GameUISystem::CreateDataModel(const std::string &modelName)
    {
        std::lock_guard<std::recursive_mutex> lock(s_GameUIData.rmlMutex);
        return s_DataModels.CreateModel(modelName, s_GameUIData.primaryContext);
    }

    void GameUISystem::RemoveDataModel(const std::string &modelName)
    {
        std::lock_guard<std::recursive_mutex> lock(s_GameUIData.rmlMutex);
        s_DataModels.RemoveModel(modelName);
    }

    void GameUISystem::ClearAllDataModels()
    {
        std::lock_guard<std::recursive_mutex> lock(s_GameUIData.rmlMutex);
        s_DataModels.ClearAll();
    }

    void GameUISystem::SetDataModelString(const std::string &modelName, const std::string &key, const std::string &value)
    {
        std::lock_guard<std::recursive_mutex> lock(s_GameUIData.rmlMutex);
        s_DataModels.SetString(modelName, key, value);
    }

    void GameUISystem::SetDataModelInt(const std::string &modelName, const std::string &key, int64_t value)
    {
        std::lock_guard<std::recursive_mutex> lock(s_GameUIData.rmlMutex);
        s_DataModels.SetInt(modelName, key, value);
    }

    void GameUISystem::SetDataModelFloat(const std::string &modelName, const std::string &key, double value)
    {
        std::lock_guard<std::recursive_mutex> lock(s_GameUIData.rmlMutex);
        s_DataModels.SetFloat(modelName, key, value);
    }

    void GameUISystem::SetDataModelBool(const std::string &modelName, const std::string &key, bool value)
    {
        std::lock_guard<std::recursive_mutex> lock(s_GameUIData.rmlMutex);
        s_DataModels.SetBool(modelName, key, value);
    }

    void GameUISystem::SetDataModelStringList(const std::string &modelName, const std::string &key, const std::vector<std::string> &items)
    {
        std::lock_guard<std::recursive_mutex> lock(s_GameUIData.rmlMutex);
        s_DataModels.SetStringList(modelName, key, items);
    }

    bool GameUISystem::GetDataModelVariant(const std::string &modelName, const std::string &key, Rml::Variant &outValue)
    {
        std::lock_guard<std::recursive_mutex> lock(s_GameUIData.rmlMutex);
        return s_DataModels.GetVariant(modelName, key, outValue);
    }

    void GameUISystem::SetDataModelEventCallback(const std::string &modelName, const std::string &eventName, std::function<void(const std::vector<std::string> &)> callback)
    {
        std::lock_guard<std::recursive_mutex> lock(s_GameUIData.rmlMutex);
        s_DataModels.SetEventCallback(modelName, eventName, std::move(callback));
    }

    void GameUISystem::BindManagedDataModelEvent(const std::string &modelName, const std::string &eventName)
    {
        std::lock_guard<std::recursive_mutex> lock(s_GameUIData.rmlMutex);
        s_DataModels.SetEventCallback(modelName, eventName, [modelName, eventName](const std::vector<std::string> &args)
        {
            std::string csv;
            for (size_t i = 0; i < args.size(); ++i)
            {
                if (i > 0) csv.push_back('\x1F');
                csv += args[i];
            }
            std::lock_guard<std::mutex> ql(s_ManagedEventMutex);
            s_ManagedEventQueue.push_back({ modelName, eventName, std::move(csv) });
        });
    }

    uint32_t GameUISystem::DrainManagedDataModelEvents(ManagedDataModelEvent *outEvents, uint32_t maxCount)
    {
        std::lock_guard<std::mutex> ql(s_ManagedEventMutex);
        const uint32_t count = std::min<uint32_t>(static_cast<uint32_t>(s_ManagedEventQueue.size()), maxCount);
        for (uint32_t i = 0; i < count; ++i)
            outEvents[i] = std::move(s_ManagedEventQueue[i]);
        if (count > 0)
            s_ManagedEventQueue.erase(s_ManagedEventQueue.begin(), s_ManagedEventQueue.begin() + count);
        return count;
    }

    bool GameUISystem::SetElementText(const std::string &elementId, const std::string &text)
    {
        std::lock_guard<std::recursive_mutex> lock(s_GameUIData.rmlMutex);
        Rml::Element *el = FindElementInPrimaryContext(elementId);
        if (!el) return false;
        el->SetInnerRML(text);
        return true;
    }

    bool GameUISystem::SetElementStyle(const std::string &elementId, const std::string &property, const std::string &value)
    {
        std::lock_guard<std::recursive_mutex> lock(s_GameUIData.rmlMutex);
        Rml::Element *el = FindElementInPrimaryContext(elementId);
        if (!el) return false;
        return el->SetProperty(property, value);
    }

    bool GameUISystem::SetElementClass(const std::string &elementId, const std::string &className, bool active)
    {
        std::lock_guard<std::recursive_mutex> lock(s_GameUIData.rmlMutex);
        Rml::Element *el = FindElementInPrimaryContext(elementId);
        if (!el) return false;
        el->SetClass(className, active);
        return true;
    }

    bool GameUISystem::SetElementAttribute(const std::string &elementId, const std::string &attr, const std::string &value)
    {
        std::lock_guard<std::recursive_mutex> lock(s_GameUIData.rmlMutex);
        Rml::Element *el = FindElementInPrimaryContext(elementId);
        if (!el) return false;
        el->SetAttribute(attr, value);
        return true;
    }

    bool GameUISystem::FocusElement(const std::string &elementId)
    {
        std::lock_guard<std::recursive_mutex> lock(s_GameUIData.rmlMutex);
        Rml::Element *el = FindElementInPrimaryContext(elementId);
        if (!el) return false;
        return el->Focus();
    }

    bool GameUISystem::ClickElement(const std::string &elementId)
    {
        std::lock_guard<std::recursive_mutex> lock(s_GameUIData.rmlMutex);
        Rml::Element *el = FindElementInPrimaryContext(elementId);
        if (!el) return false;
        el->Click();
        return true;
    }

    std::string GameUISystem::GetFocusedElementId()
    {
        std::lock_guard<std::recursive_mutex> lock(s_GameUIData.rmlMutex);
        if (!s_GameUIData.primaryContext) return {};
        Rml::Element *focused = s_GameUIData.primaryContext->GetFocusElement();
        return focused ? focused->GetId() : std::string{};
    }

    bool GameUISystem::HasElementClass(const std::string &elementId, const std::string &className)
    {
        std::lock_guard<std::recursive_mutex> lock(s_GameUIData.rmlMutex);
        Rml::Element *el = FindElementInPrimaryContext(elementId);
        return el ? el->IsClassSet(className) : false;
    }

    std::string GameUISystem::GetElementAttribute(const std::string &elementId, const std::string &attr)
    {
        std::lock_guard<std::recursive_mutex> lock(s_GameUIData.rmlMutex);
        Rml::Element *el = FindElementInPrimaryContext(elementId);
        return el ? el->GetAttribute<Rml::String>(attr, "") : std::string{};
    }

    bool GameUISystem::GetDataModelBool(const std::string &modelName, const std::string &key, bool &outValue)
    {
        std::lock_guard<std::recursive_mutex> lock(s_GameUIData.rmlMutex);
        Rml::Variant v;
        if (!s_DataModels.GetVariant(modelName, key, v))
            return false;
        outValue = v.Get<bool>(false);
        return true;
    }

    bool GameUISystem::GetDataModelFloat(const std::string &modelName, const std::string &key, double &outValue)
    {
        std::lock_guard<std::recursive_mutex> lock(s_GameUIData.rmlMutex);
        Rml::Variant v;
        if (!s_DataModels.GetVariant(modelName, key, v))
            return false;
        outValue = v.Get<double>(0.0);
        return true;
    }

    std::string GameUISystem::GetLastTriggeredSfx()
    {
        std::lock_guard<std::mutex> lock(s_LastSfxMutex);
        return s_LastTriggeredSfx;
    }

    void GameUISystem::ClearLastTriggeredSfx()
    {
        std::lock_guard<std::mutex> lock(s_LastSfxMutex);
        s_LastTriggeredSfx.clear();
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
            { ".rml", ".rcss", ".html", ".htm", ".css" });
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
