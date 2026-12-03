// Copyright (c) 2026 Evangelion Manuhutu

#pragma once
#ifndef IGN_LUA_ENGINE_HPP
#define IGN_LUA_ENGINE_HPP

#include "ignite/core/base.hpp"
#include "ignite/core/subsystem.hpp"

#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>

struct lua_State;

namespace ignite
{
    class Scene;
}

namespace ignite::lua
{
    enum class LuaLibraryMode : uint8_t
    {
        Full = 0,
        Sandboxed = 1
    };

    class IGN_API LuaStackGuard
    {
    public:
        explicit LuaStackGuard(lua_State *state);
        ~LuaStackGuard();

        LuaStackGuard(const LuaStackGuard &) = delete;
        LuaStackGuard &operator=(const LuaStackGuard &) = delete;
        LuaStackGuard(LuaStackGuard &&other) noexcept;
        LuaStackGuard &operator=(LuaStackGuard &&other) noexcept;

    private:
        lua_State *m_State = nullptr;
        int m_Top = 0;
    };

    class IGN_API LuaVM
    {
    public:
        explicit LuaVM(LuaLibraryMode mode = LuaLibraryMode::Full, Scene *scene = nullptr);
        ~LuaVM();

        LuaVM(const LuaVM &) = delete;
        LuaVM &operator=(const LuaVM &) = delete;

        bool IsInitialized() const { return m_State != nullptr; }
        lua_State *GetState() const { return m_State; }

        void SetActiveScene(Scene *scene);
        Scene *GetActiveScene() const { return m_ActiveScene; }
        static Scene *GetActiveScene(lua_State *state);

        int CreateIsolatedEnvironment();
        void ReleaseRef(int &ref);

        bool LoadChunkTable(const std::string &source, const std::string &chunkName, int envRef, int &outTableRef, std::string &outError);
        bool LoadFileTable(const std::filesystem::path &absolutePath, int envRef, int &outTableRef, std::string &outError);

        bool InvokeTableCallback(
            int callbacksRef,
            const char *callbackName,
            const std::string &contextLabel,
            const std::function<int(lua_State *)> &pushArgs = {},
            bool *outFound = nullptr);

        bool ExecuteSnippet(const std::string &code, std::string &outResult, std::string &outError);

    private:
        void OpenLibraries(LuaLibraryMode mode);

        lua_State *m_State = nullptr;
        Scene *m_ActiveScene = nullptr;
        bool m_OwnsState = true;
    };

    class IGN_API LuaEngine : public Subsystem
    {
    public:
        void Init() override;
        void Shutdown() override;

        static bool IsInitialized();
        static LuaVM *GetVM();
        static lua_State *GetState();

        static void SetActiveScene(Scene *scene);
        static Scene *GetActiveScene();

        static bool ExecuteSnippet(const std::string &code, std::string &outResult, std::string &outError);
    };
}

#endif
