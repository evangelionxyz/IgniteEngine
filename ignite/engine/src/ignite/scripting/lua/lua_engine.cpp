// Copyright (c) 2026 Evangelion Manuhutu

#include "ignite_pch.hpp"
#include "lua_engine.hpp"
#include "lua.hpp"

#include "ignite/core/logger.hpp"

extern "C"
{
#include <lua.h>
#include <lauxlib.h>
#include <lualib.h>
}

#include <utility>

namespace ignite::lua
{
    namespace
    {
        // Unique registry key address for storing the active Scene* on any lua_State.
        int kActiveSceneRegistryKey = 0;

        struct LuaEngineState
        {
            bool initialized = false;
            std::unique_ptr<LuaVM> sharedVM;
        };

        LuaEngineState s_LuaEngineState;
    }

    // -------------------------------------------------------------------------
    // LuaStackGuard
    // -------------------------------------------------------------------------
    LuaStackGuard::LuaStackGuard(lua_State *state)
        : m_State(state), m_Top(state ? lua_gettop(state) : 0)
    {
    }

    LuaStackGuard::~LuaStackGuard()
    {
        if (m_State)
        {
            lua_settop(m_State, m_Top);
        }
    }

    LuaStackGuard::LuaStackGuard(LuaStackGuard &&other) noexcept
        : m_State(other.m_State), m_Top(other.m_Top)
    {
        other.m_State = nullptr;
        other.m_Top = 0;
    }

    LuaStackGuard &LuaStackGuard::operator=(LuaStackGuard &&other) noexcept
    {
        if (this != &other)
        {
            if (m_State)
            {
                lua_settop(m_State, m_Top);
            }
            m_State = other.m_State;
            m_Top = other.m_Top;
            other.m_State = nullptr;
            other.m_Top = 0;
        }
        return *this;
    }

    // -------------------------------------------------------------------------
    // LuaVM
    // -------------------------------------------------------------------------
    LuaVM::LuaVM(LuaLibraryMode mode, Scene *scene)
        : m_State(luaL_newstate()), m_ActiveScene(scene), m_OwnsState(true)
    {
        if (!m_State)
        {
            LOG_ERROR("[LuaVM] Failed to create Lua state");
            return;
        }

        OpenLibraries(mode);
        SetActiveScene(scene);
        lua::RegisterBindings(m_State, scene);
    }

    LuaVM::~LuaVM()
    {
        if (m_OwnsState && m_State)
        {
            lua_close(m_State);
        }
        m_State = nullptr;
        m_ActiveScene = nullptr;
    }

    void LuaVM::OpenLibraries(LuaLibraryMode mode)
    {
        if (!m_State)
            return;

        if (mode == LuaLibraryMode::Full)
        {
            luaL_openlibs(m_State);
            return;
        }

        // Sandboxed safe subset for top-level metadata/field inspection
        luaL_requiref(m_State, "_G", luaopen_base, 1);
        lua_pop(m_State, 1);
        luaL_requiref(m_State, LUA_MATHLIBNAME, luaopen_math, 1);
        lua_pop(m_State, 1);
        luaL_requiref(m_State, LUA_TABLIBNAME, luaopen_table, 1);
        lua_pop(m_State, 1);
        luaL_requiref(m_State, LUA_STRLIBNAME, luaopen_string, 1);
        lua_pop(m_State, 1);
        luaL_requiref(m_State, LUA_UTF8LIBNAME, luaopen_utf8, 1);
        lua_pop(m_State, 1);
    }

    void LuaVM::SetActiveScene(Scene *scene)
    {
        m_ActiveScene = scene;
        if (!m_State)
            return;

        LuaStackGuard guard(m_State);
        lua_pushlightuserdata(m_State, &kActiveSceneRegistryKey);
        lua_pushlightuserdata(m_State, scene);
        lua_settable(m_State, LUA_REGISTRYINDEX);
    }

    Scene *LuaVM::GetActiveScene(lua_State *state)
    {
        if (!state)
            return nullptr;

        LuaStackGuard guard(state);
        lua_pushlightuserdata(state, &kActiveSceneRegistryKey);
        lua_gettable(state, LUA_REGISTRYINDEX);
        Scene *scene = lua_islightuserdata(state, -1)
            ? static_cast<Scene *>(lua_touserdata(state, -1))
            : nullptr;
        return scene;
    }

    int LuaVM::CreateIsolatedEnvironment()
    {
        if (!m_State)
            return LUA_NOREF;

        LuaStackGuard guard(m_State);
        lua_newtable(m_State);
        lua_newtable(m_State);
        lua_pushglobaltable(m_State);
        lua_setfield(m_State, -2, "__index");
        lua_setmetatable(m_State, -2);
        return luaL_ref(m_State, LUA_REGISTRYINDEX);
    }

    void LuaVM::ReleaseRef(int &ref)
    {
        if (m_State && ref != LUA_NOREF && ref != LUA_REFNIL)
        {
            luaL_unref(m_State, LUA_REGISTRYINDEX, ref);
        }
        ref = LUA_NOREF;
    }

    bool LuaVM::LoadChunkTable(const std::string &source, const std::string &chunkName, int envRef, int &outTableRef, std::string &outError)
    {
        outError.clear();
        if (!m_State)
        {
            outError = "Lua state is not initialized";
            return false;
        }

        LuaStackGuard guard(m_State);

        if (luaL_loadbuffer(m_State, source.data(), source.size(), chunkName.c_str()) != LUA_OK)
        {
            outError = LuaErrorMessage(m_State);
            return false;
        }

        if (envRef != LUA_NOREF && envRef != LUA_REFNIL)
        {
            lua_rawgeti(m_State, LUA_REGISTRYINDEX, envRef);
            if (!lua_setupvalue(m_State, -2, 1))
            {
                outError = "Script chunk has no environment upvalue";
                return false;
            }
        }

        if (lua_pcall(m_State, 0, 1, 0) != LUA_OK)
        {
            outError = LuaErrorMessage(m_State);
            return false;
        }

        if (!lua_istable(m_State, -1))
        {
            outError = "Script must return a callback table";
            return false;
        }

        ReleaseRef(outTableRef);
        outTableRef = luaL_ref(m_State, LUA_REGISTRYINDEX);
        return true;
    }

    bool LuaVM::LoadFileTable(const std::filesystem::path &absolutePath, int envRef, int &outTableRef, std::string &outError)
    {
        outError.clear();
        if (!m_State)
        {
            outError = "Lua state is not initialized";
            return false;
        }

        LuaStackGuard guard(m_State);

        if (luaL_loadfile(m_State, absolutePath.string().c_str()) != LUA_OK)
        {
            outError = LuaErrorMessage(m_State);
            return false;
        }

        if (envRef != LUA_NOREF && envRef != LUA_REFNIL)
        {
            lua_rawgeti(m_State, LUA_REGISTRYINDEX, envRef);
            if (!lua_setupvalue(m_State, -2, 1))
            {
                outError = "Script has no environment upvalue";
                return false;
            }
        }

        if (lua_pcall(m_State, 0, 1, 0) != LUA_OK)
        {
            outError = LuaErrorMessage(m_State);
            return false;
        }

        if (!lua_istable(m_State, -1))
        {
            outError = "Script must return a callback table";
            return false;
        }

        ReleaseRef(outTableRef);
        outTableRef = luaL_ref(m_State, LUA_REGISTRYINDEX);
        return true;
    }

    bool LuaVM::InvokeTableCallback(
        int callbacksRef,
        const char *callbackName,
        const std::string &contextLabel,
        const std::function<int(lua_State *)> &pushArgs,
        bool *outFound)
    {
        if (outFound)
            *outFound = false;

        if (!m_State || !callbackName || callbacksRef == LUA_NOREF || callbacksRef == LUA_REFNIL)
            return false;

        LuaStackGuard guard(m_State);
        lua_rawgeti(m_State, LUA_REGISTRYINDEX, callbacksRef);
        if (!lua_istable(m_State, -1))
            return false;

        lua_pushstring(m_State, callbackName);
        lua_rawget(m_State, -2);

        if (lua_isnil(m_State, -1))
            return true;

        if (!lua_isfunction(m_State, -1))
        {
            LOG_ERROR("[Lua] Callback '{}' in {} is not a function", callbackName, contextLabel);
            return false;
        }

        if (outFound)
            *outFound = true;

        const int argCount = pushArgs ? pushArgs(m_State) : 0;
        if (lua_pcall(m_State, argCount, 0, 0) != LUA_OK)
        {
            LOG_ERROR("[Lua] Callback '{}' failed in {}: {}", callbackName, contextLabel, LuaErrorMessage(m_State));
            return false;
        }

        return true;
    }

    bool LuaVM::ExecuteSnippet(const std::string &code, std::string &outResult, std::string &outError)
    {
        outResult.clear();
        outError.clear();

        if (!m_State)
        {
            outError = "Lua state is not initialized";
            return false;
        }

        const int baseTop = lua_gettop(m_State);
        LuaStackGuard guard(m_State);

        if (luaL_loadbuffer(m_State, code.data(), code.size(), "agent_snippet") != LUA_OK)
        {
            outError = LuaErrorMessage(m_State);
            return false;
        }

        if (lua_pcall(m_State, 0, LUA_MULTRET, 0) != LUA_OK)
        {
            outError = LuaErrorMessage(m_State);
            return false;
        }

        const int retCount = lua_gettop(m_State) - baseTop;
        for (int i = 1; i <= retCount; ++i)
        {
            const int idx = baseTop + i;
            if (i > 1)
                outResult += ", ";

            if (lua_isboolean(m_State, idx))
                outResult += lua_toboolean(m_State, idx) ? "true" : "false";
            else if (lua_isnil(m_State, idx))
                outResult += "nil";
            else if (const char *s = luaL_tolstring(m_State, idx, nullptr))
            {
                outResult += s;
                lua_pop(m_State, 1);
            }
        }

        return true;
    }

    // -------------------------------------------------------------------------
    // LuaEngine Subsystem
    // -------------------------------------------------------------------------
    void LuaEngine::Init()
    {
        if (s_LuaEngineState.initialized)
            return;

        s_LuaEngineState.sharedVM = std::make_unique<LuaVM>(LuaLibraryMode::Full, nullptr);
        s_LuaEngineState.initialized = s_LuaEngineState.sharedVM && s_LuaEngineState.sharedVM->IsInitialized();
        if (s_LuaEngineState.initialized)
        {
            LOG_INFO("[LuaEngine] Shared Lua 5.4 VM initialized");
        }
    }

    void LuaEngine::Shutdown()
    {
        s_LuaEngineState.sharedVM.reset();
        s_LuaEngineState.initialized = false;
    }

    bool LuaEngine::IsInitialized()
    {
        return s_LuaEngineState.initialized && s_LuaEngineState.sharedVM != nullptr;
    }

    LuaVM *LuaEngine::GetVM()
    {
        return s_LuaEngineState.sharedVM.get();
    }

    lua_State *LuaEngine::GetState()
    {
        return s_LuaEngineState.sharedVM ? s_LuaEngineState.sharedVM->GetState() : nullptr;
    }

    void LuaEngine::SetActiveScene(Scene *scene)
    {
        if (s_LuaEngineState.sharedVM)
        {
            s_LuaEngineState.sharedVM->SetActiveScene(scene);
        }
    }

    Scene *LuaEngine::GetActiveScene()
    {
        return s_LuaEngineState.sharedVM ? s_LuaEngineState.sharedVM->GetActiveScene() : nullptr;
    }

    bool LuaEngine::ExecuteSnippet(const std::string &code, std::string &outResult, std::string &outError)
    {
        if (!s_LuaEngineState.sharedVM)
        {
            outResult.clear();
            outError = "LuaEngine is not initialized";
            return false;
        }
        return s_LuaEngineState.sharedVM->ExecuteSnippet(code, outResult, outError);
    }
}
