// Copyright (c) 2026 Evangelion Manuhutu

#include "ignite_pch.hpp"
#include "lua.hpp"

#include "ignite/core/input/input_system.hpp"
#include "ignite/graphics/ui/game_ui_system.hpp"

extern "C"
{
#include <lua.h>
#include <lauxlib.h>
}

namespace ignite::lua
{
    namespace
    {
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
        lua_setfield(state, -2, "UI");
    }
}
