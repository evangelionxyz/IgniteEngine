// Copyright (c) 2026 Evangelion Manuhutu

#include "ignite_pch.hpp"
#include "lua.hpp"

#include "ignite/core/input/input_system.hpp"
#include "ignite/graphics/ui/game_ui_system.hpp"
#include "ignite/scripting/lua/lua_engine.hpp"

#include <RmlUi/Core/Variant.h>

#include <unordered_map>
#include <vector>

extern "C"
{
#include <lua.h>
#include <lauxlib.h>
}

namespace ignite::lua
{
    namespace
    {
        struct LuaUiEventRef
        {
            lua_State *state = nullptr;
            int ref = LUA_NOREF;
        };

        std::unordered_map<std::string, LuaUiEventRef> s_LuaUiEventRefs;

        void ReleaseUiEventRef(const std::string &key)
        {
            auto it = s_LuaUiEventRefs.find(key);
            if (it == s_LuaUiEventRefs.end())
                return;
            if (it->second.state && LuaEngine::IsInitialized() && LuaEngine::GetState() == it->second.state && it->second.ref != LUA_NOREF)
            {
                luaL_unref(it->second.state, LUA_REGISTRYINDEX, it->second.ref);
            }
            s_LuaUiEventRefs.erase(it);
        }

        int LuaUIIsMouseOverUI(lua_State *state)
        {
            const glm::vec2 pos = InputSystem::GetGameplayMousePosition();
            lua_pushboolean(state, GameUISystem::IsMouseOverUI(pos.x, pos.y));
            return 1;
        }

        int LuaUIGetHoveredElement(lua_State *state)
        {
            const std::string &name = GameUISystem::GetHoveredItemName();
            if (name.empty())
                lua_pushnil(state);
            else
                lua_pushlstring(state, name.data(), name.size());
            return 1;
        }

        int LuaUISetDebuggerVisible(lua_State *state)
        {
            const bool visible = lua_toboolean(state, 1) != 0;
            GameUISystem::SetDebuggerVisible(visible);
            return 0;
        }

        int LuaUIIsDebuggerVisible(lua_State *state)
        {
            lua_pushboolean(state, GameUISystem::IsDebuggerVisible());
            return 1;
        }

        int LuaUIToggleDebugger(lua_State *)
        {
            GameUISystem::ToggleDebugger();
            return 0;
        }

        int LuaUITriggerHotReload(lua_State *)
        {
            GameUISystem::TriggerHotReload();
            return 0;
        }

        int LuaUISetHotReloadEnabled(lua_State *state)
        {
            GameUISystem::SetHotReloadEnabled(lua_toboolean(state, 1) != 0);
            return 0;
        }

        int LuaUIIsTextInputFocused(lua_State *state)
        {
            lua_pushboolean(state, GameUISystem::IsTextInputFocused());
            return 1;
        }

        int LuaUICreateModel(lua_State *state)
        {
            const char *name = luaL_checkstring(state, 1);
            lua_pushboolean(state, GameUISystem::CreateDataModel(name));
            return 1;
        }

        int LuaUIRemoveModel(lua_State *state)
        {
            const char *name = luaL_checkstring(state, 1);
            const std::string prefix = std::string(name) + "::";
            std::vector<std::string> toErase;
            for (const auto &[k, _] : s_LuaUiEventRefs)
            {
                if (k.rfind(prefix, 0) == 0)
                    toErase.push_back(k);
            }
            for (const std::string &k : toErase)
                ReleaseUiEventRef(k);
            GameUISystem::RemoveDataModel(name);
            return 0;
        }

        int LuaUISetValue(lua_State *state)
        {
            const char *model = luaL_checkstring(state, 1);
            const char *key = luaL_checkstring(state, 2);
            const int t = lua_type(state, 3);
            if (t == LUA_TBOOLEAN)
            {
                GameUISystem::SetDataModelBool(model, key, lua_toboolean(state, 3) != 0);
            }
            else if (t == LUA_TNUMBER)
            {
                if (lua_isinteger(state, 3))
                    GameUISystem::SetDataModelInt(model, key, static_cast<int64_t>(lua_tointeger(state, 3)));
                else
                    GameUISystem::SetDataModelFloat(model, key, static_cast<double>(lua_tonumber(state, 3)));
            }
            else if (t == LUA_TSTRING)
            {
                size_t len = 0;
                const char *str = lua_tolstring(state, 3, &len);
                GameUISystem::SetDataModelString(model, key, std::string(str, len));
            }
            return 0;
        }

        int LuaUIGetValue(lua_State *state)
        {
            const char *model = luaL_checkstring(state, 1);
            const char *key = luaL_checkstring(state, 2);
            Rml::Variant val;
            if (!GameUISystem::GetDataModelVariant(model, key, val))
            {
                lua_pushnil(state);
                return 1;
            }
            switch (val.GetType())
            {
            case Rml::Variant::BOOL:
                lua_pushboolean(state, val.Get<bool>() ? 1 : 0);
                return 1;
            case Rml::Variant::INT:
                lua_pushinteger(state, val.Get<int>());
                return 1;
            case Rml::Variant::INT64:
                lua_pushinteger(state, static_cast<lua_Integer>(val.Get<int64_t>()));
                return 1;
            case Rml::Variant::FLOAT:
            case Rml::Variant::DOUBLE:
                lua_pushnumber(state, val.Get<double>());
                return 1;
            case Rml::Variant::STRING:
            {
                const Rml::String s = val.Get<Rml::String>();
                lua_pushlstring(state, s.data(), s.size());
                return 1;
            }
            default:
                lua_pushnil(state);
                return 1;
            }
        }

        int LuaUISetList(lua_State *state)
        {
            const char *model = luaL_checkstring(state, 1);
            const char *key = luaL_checkstring(state, 2);
            luaL_checktype(state, 3, LUA_TTABLE);
            std::vector<std::string> items;
            const lua_Integer n = luaL_len(state, 3);
            items.reserve(static_cast<size_t>(std::max<lua_Integer>(0, n)));
            for (lua_Integer i = 1; i <= n; ++i)
            {
                lua_geti(state, 3, i);
                if (lua_isstring(state, -1))
                {
                    size_t len = 0;
                    const char *s = lua_tolstring(state, -1, &len);
                    items.emplace_back(s, len);
                }
                lua_pop(state, 1);
            }
            GameUISystem::SetDataModelStringList(model, key, items);
            return 0;
        }

        int LuaUIOnEvent(lua_State *state)
        {
            const char *model = luaL_checkstring(state, 1);
            const char *eventName = luaL_checkstring(state, 2);
            luaL_checktype(state, 3, LUA_TFUNCTION);

            const std::string refKey = std::string(model) + "::" + std::string(eventName);
            ReleaseUiEventRef(refKey);

            lua_pushvalue(state, 3);
            const int ref = luaL_ref(state, LUA_REGISTRYINDEX);
            s_LuaUiEventRefs[refKey] = LuaUiEventRef{ state, ref };

            GameUISystem::SetDataModelEventCallback(
                model,
                eventName,
                [refKey](const std::vector<std::string> &args)
                {
                    auto it = s_LuaUiEventRefs.find(refKey);
                    if (it == s_LuaUiEventRefs.end() || !it->second.state || !LuaEngine::IsInitialized() || LuaEngine::GetState() != it->second.state)
                        return;
                    lua_State *L = it->second.state;
                    lua_rawgeti(L, LUA_REGISTRYINDEX, it->second.ref);
                    if (!lua_isfunction(L, -1))
                    {
                        lua_pop(L, 1);
                        return;
                    }
                    lua_createtable(L, static_cast<int>(args.size()), 0);
                    for (size_t i = 0; i < args.size(); ++i)
                    {
                        lua_pushlstring(L, args[i].data(), args[i].size());
                        lua_rawseti(L, -2, static_cast<lua_Integer>(i + 1));
                    }
                    if (lua_pcall(L, 1, 0, 0) != LUA_OK)
                    {
                        LOG_ERROR("[Lua UI Event] Error in '{}': {}", refKey, lua_tostring(L, -1));
                        lua_pop(L, 1);
                    }
                });
            return 0;
        }
        int LuaUIWorldToScreenEx(lua_State *state)
        {
            const float x = static_cast<float>(luaL_checknumber(state, 1));
            const float y = static_cast<float>(luaL_checknumber(state, 2));
            const float z = static_cast<float>(luaL_checknumber(state, 3));
            Scene *scene = static_cast<Scene *>(lua_touserdata(state, lua_upvalueindex(1)));
            if (!scene) { lua_pushnil(state); return 1; }
            Entity camEnt = scene->GetPrimaryCamera();
            if (!camEnt.IsValid() || !camEnt.HasComponent<CameraComponent>()) { lua_pushnil(state); return 1; }
            auto &cc = camEnt.GetComponent<CameraComponent>();
            const glm::uvec2 vp = cc.camera.GetViewportSize();
            const float w = static_cast<float>(std::max(1u, vp.x));
            const float h = static_cast<float>(std::max(1u, vp.y));
            const glm::vec3 worldPos(x, y, z);
            const glm::vec4 clip = (cc.camera.GetProjection() * cc.camera.GetView()) * glm::vec4(worldPos, 1.0f);
            const bool behind = clip.w <= 1e-4f;
            const glm::vec2 ndc = !behind ? glm::vec2(clip.x / clip.w, clip.y / clip.w) : glm::vec2(0.0f);
            const bool onScreen = !behind && ndc.x >= -1.0f && ndc.x <= 1.0f && ndc.y >= -1.0f && ndc.y <= 1.0f;
            lua_newtable(state);
            lua_pushnumber(state, (ndc.x * 0.5f + 0.5f) * w); lua_setfield(state, -2, "x");
            lua_pushnumber(state, (0.5f - ndc.y * 0.5f) * h); lua_setfield(state, -2, "y");
            lua_pushboolean(state, behind); lua_setfield(state, -2, "isBehind");
            lua_pushboolean(state, onScreen); lua_setfield(state, -2, "isOnScreen");
            lua_pushnumber(state, glm::length(worldPos - cc.camera.position)); lua_setfield(state, -2, "distance");
            return 1;
        }
    }

    void ClearUIEventRefs()
    {
        std::vector<std::string> keys;
        keys.reserve(s_LuaUiEventRefs.size());
        for (const auto &[k, _] : s_LuaUiEventRefs)
            keys.push_back(k);
        for (const std::string &k : keys)
            ReleaseUiEventRef(k);
    }

    void RegisterUIBindings(lua_State *state, Scene *scene)
    {
        (void)scene;
        if (!state || !lua_istable(state, -1))
            return;

        // Expects the `Ignite` global table at the top of the stack.
        lua_newtable(state);
        lua_pushcfunction(state, LuaUIIsMouseOverUI); lua_setfield(state, -2, "IsMouseOverUI");
        lua_pushcfunction(state, LuaUIGetHoveredElement); lua_setfield(state, -2, "GetHoveredElement");
        lua_pushcfunction(state, LuaUISetDebuggerVisible); lua_setfield(state, -2, "SetDebuggerVisible");
        lua_pushcfunction(state, LuaUIIsDebuggerVisible); lua_setfield(state, -2, "IsDebuggerVisible");
        lua_pushcfunction(state, LuaUIToggleDebugger); lua_setfield(state, -2, "ToggleDebugger");
        lua_pushcfunction(state, LuaUITriggerHotReload); lua_setfield(state, -2, "TriggerHotReload");
        lua_pushcfunction(state, LuaUISetHotReloadEnabled); lua_setfield(state, -2, "SetHotReloadEnabled");
        lua_pushcfunction(state, LuaUIIsTextInputFocused); lua_setfield(state, -2, "IsTextInputFocused");
        lua_pushcfunction(state, LuaUICreateModel); lua_setfield(state, -2, "CreateModel");
        lua_pushcfunction(state, LuaUIRemoveModel); lua_setfield(state, -2, "RemoveModel");
        lua_pushcfunction(state, LuaUISetValue); lua_setfield(state, -2, "SetValue");
        lua_pushcfunction(state, LuaUIGetValue); lua_setfield(state, -2, "GetValue");
        lua_pushcfunction(state, LuaUISetList); lua_setfield(state, -2, "SetList");
        lua_pushcfunction(state, LuaUIOnEvent); lua_setfield(state, -2, "OnEvent");
        lua_pushlightuserdata(state, scene);
        lua_pushcclosure(state, LuaUIWorldToScreenEx, 1);
        lua_setfield(state, -2, "WorldToScreenEx");
        lua_setfield(state, -2, "UI");
    }
}
