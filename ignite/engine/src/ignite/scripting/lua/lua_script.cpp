// Copyright (c) 2026 Evangelion Manuhutu

#include "ignite_pch.hpp"
#include "lua_script.hpp"
#include "lua.hpp"
#include "lua_engine.hpp"
#include "ignite/core/logger.hpp"

#include <fstream>
#include <mutex>
#include <sstream>
#include <unordered_map>

extern "C"
{
#include <lua.h>
#include <lauxlib.h>
#include <lualib.h>
}

namespace ignite::lua
{
    namespace
    {
        struct CachedLuaSchema
        {
            std::filesystem::file_time_type lastWriteTime{};
            std::vector<LuaFieldDesc> fields;
        };

        std::mutex s_SchemaCacheMutex;
        std::unordered_map<std::filesystem::path, CachedLuaSchema> s_SchemaCache;
    }

    Script::Script(const std::filesystem::path &filepath)
        : m_Filepath(filepath)
    {
        LoadFromFile(filepath);
    }

    bool Script::ExtractFields()
    {
        return ExtractFieldsFromSource(m_Source, m_Fields, m_Filepath.generic_string());
    }

    bool Script::LoadFromFile(const std::filesystem::path &filepath)
    {
        m_Filepath = filepath;
        if (!std::filesystem::exists(filepath))
        {
            LOG_ERROR("[LuaScript] File does not exist: {}", filepath.generic_string());
            m_Ready = false;
            m_Fields.clear();
            return false;
        }

        std::ifstream file(filepath);
        if (!file.is_open())
        {
            LOG_ERROR("[LuaScript] Failed to open file: {}", filepath.generic_string());
            m_Ready = false;
            m_Fields.clear();
            return false;
        }

        std::stringstream buffer;
        buffer << file.rdbuf();
        m_Source = buffer.str();
        ExtractFields();
        m_Ready = true;
        m_Dirty = false;
        return true;
    }

    bool Script::Reload()
    {
        InvalidateFieldCache(m_Filepath);
        return LoadFromFile(m_Filepath);
    }

    Ref<Script> Script::Create(const std::filesystem::path &filepath)
    {
        return CreateRef<lua::Script>(filepath);
    }

    bool Script::ExtractFieldsFromSource(const std::string &source, std::vector<LuaFieldDesc> &outFields, const std::string &debugName)
    {
        outFields.clear();
        if (source.empty())
            return true;

        LuaVM vm(LuaLibraryMode::Sandboxed, nullptr);
        if (!vm.IsInitialized())
            return false;

        lua_State *state = vm.GetState();
        LuaStackGuard guard(state);

        int envRef = vm.CreateIsolatedEnvironment();
        int tableRef = LUA_NOREF;
        std::string error;
        const std::string chunkName = "@" + debugName;
        if (!vm.LoadChunkTable(source, chunkName, envRef, tableRef, error))
        {
            LOG_WARN("[LuaScript] Field inspection failed for '{}': {}", debugName, error);
            vm.ReleaseRef(envRef);
            return false;
        }

        lua_rawgeti(state, LUA_REGISTRYINDEX, tableRef);
        const bool ok = lua_istable(state, -1) && lua::ExtractFieldDescriptorsFromTable(state, -1, outFields);

        vm.ReleaseRef(tableRef);
        vm.ReleaseRef(envRef);
        return ok;
    }

    std::vector<LuaFieldDesc> Script::GetOrInspectFields(const std::filesystem::path &filepath)
    {
        if (filepath.empty())
            return {};

        std::error_code ec;
        const std::filesystem::path normalized = filepath.lexically_normal();
        if (!std::filesystem::exists(normalized, ec))
            return {};

        const auto writeTime = std::filesystem::last_write_time(normalized, ec);

        std::lock_guard<std::mutex> lock(s_SchemaCacheMutex);
        auto it = s_SchemaCache.find(normalized);
        if (it != s_SchemaCache.end() && it->second.lastWriteTime == writeTime)
        {
            return it->second.fields;
        }

        std::ifstream file(normalized);
        if (!file.is_open())
            return {};

        std::stringstream buffer;
        buffer << file.rdbuf();

        CachedLuaSchema entry;
        entry.lastWriteTime = writeTime;
        ExtractFieldsFromSource(buffer.str(), entry.fields, normalized.generic_string());

        auto [insertedIt, _] = s_SchemaCache.insert_or_assign(normalized, std::move(entry));
        return insertedIt->second.fields;
    }

    void Script::InvalidateFieldCache(const std::filesystem::path &filepath)
    {
        std::lock_guard<std::mutex> lock(s_SchemaCacheMutex);
        if (filepath.empty())
            s_SchemaCache.clear();
        else
            s_SchemaCache.erase(filepath.lexically_normal());
    }
}

