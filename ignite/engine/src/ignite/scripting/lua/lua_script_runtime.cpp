// Copyright (c) 2026 Evangelion Manuhutu

#include "ignite_pch.hpp"

#include "lua_script_runtime.hpp"
#include "ignite/scene/scene.hpp"

#include "ignite/scene/component.hpp"
#include "ignite/project/project.hpp"
#include "ignite/core/application.hpp"
#include "ignite/core/logger.hpp"
#include "ignite/core/input/input_system.hpp"
#include "ignite/physics/2d/physics_2d_component.hpp"
#include "ignite/asset/asset_manager.hpp"

#include "lua.hpp"
#include "lua_script.hpp"

#include <glm/gtx/quaternion.hpp>
#include <cstring>
#include <algorithm>

extern "C"
{
#include <lua.h>
#include <lauxlib.h>
#include <lualib.h>
}

namespace ignite::lua
{
    // ===========================================
    // Lua Script Runtime
    // ===========================================

    ScriptRuntime::ScriptRuntime(Scene *scene)
        : m_Scene(scene), m_VM(CreateScope<LuaVM>(LuaLibraryMode::Full, scene))
    {
        if (!m_VM || !m_VM->IsInitialized())
        {
            LOG_ERROR("[Lua] Failed to create Lua VM");
        }
    }

    ScriptRuntime::~ScriptRuntime()
    {
        for (auto &[path, token] : m_WatchedFiles)
        {
            FileWatcher::Unwatch(token);
        }
        m_WatchedFiles.clear();

        if (m_Scene && m_Scene->registry)
        {
            for (entt::entity e : m_Scene->registry->view<BehaviorTreeComponent>())
            {
                auto &btc = m_Scene->registry->get<BehaviorTreeComponent>(e);
                if (btc.runner)
                    btc.runner->SetRoot(nullptr);
            }
        }

        if (m_VM && m_VM->IsInitialized())
        {
            for (auto &[id, instance] : m_Instances)
            {
                Invoke(id, instance, "on_destroy", 0.0f, false);
                m_VM->ReleaseRef(instance.callbacksRef);
                m_VM->ReleaseRef(instance.environmentRef);
            }
        }
        m_Instances.clear();
        m_VM.reset();
    }

    std::filesystem::path ScriptRuntime::ResolvePath(const std::filesystem::path &path) const
    {
        if (path.is_absolute()) return path.lexically_normal();
        Project *project = m_Scene ? m_Scene->GetProject() : nullptr;
        return project ? (project->GetDirectory() / path).lexically_normal() : path;
    }

    void ScriptRuntime::WatchScriptFile(const std::filesystem::path &absolutePath)
    {
        if (absolutePath.empty() || m_WatchedFiles.contains(absolutePath))
            return;

        if (std::filesystem::exists(absolutePath))
        {
            FileWatchToken token = FileWatcher::WatchFile(absolutePath, [this, absolutePath](const FileChangeEvent &event)
            {
                if (event.type != FileChangeType::Removed)
                {
                    std::lock_guard<std::mutex> lock(m_ReloadMutex);
                    m_PendingReloads.insert(absolutePath);
                }
            });

            if (token != kInvalidFileWatchToken)
            {
                m_WatchedFiles[absolutePath] = token;
            }
        }
    }

    void ScriptRuntime::UnwatchUnusedFiles()
    {
        std::vector<std::filesystem::path> unused;
        for (const auto &[watchedPath, token] : m_WatchedFiles)
        {
            bool inUse = false;
            for (const auto &[id, instance] : m_Instances)
            {
                if (ResolvePath(instance.path) == watchedPath)
                {
                    inUse = true;
                    break;
                }
            }
            if (!inUse)
            {
                unused.push_back(watchedPath);
            }
        }

        for (const auto &path : unused)
        {
            FileWatcher::Unwatch(m_WatchedFiles[path]);
            m_WatchedFiles.erase(path);
        }
    }

    void ScriptRuntime::CreateInstance(UUID entityId, const std::filesystem::path &scriptPath, AssetHandle scriptHandle)
    {
        if (!IsInitialized() || !m_Scene || scriptPath.empty()) return;
        DestroyInstance(entityId);

        Instance instance;
        instance.handle = scriptHandle;
        instance.path = scriptPath;
        const std::filesystem::path absolutePath = ResolvePath(scriptPath);

        instance.environmentRef = m_VM->CreateIsolatedEnvironment();
        std::string loadError;
        if (!m_VM->LoadFileTable(absolutePath, instance.environmentRef, instance.callbacksRef, loadError))
        {
            LOG_ERROR("[Lua] Failed loading '{}' for entity {}: {}",
                scriptPath.generic_string(), static_cast<uint64_t>(entityId), loadError);
            m_VM->ReleaseRef(instance.environmentRef);
            return;
        }

        m_Instances.emplace(entityId, instance);

        // Register file watch
        WatchScriptFile(absolutePath);

        auto it = m_Instances.find(entityId);
        ApplyEntityFields(entityId, it->second);
        if (!Invoke(entityId, it->second, "on_create", 0.0f, false))
            DestroyInstance(entityId);
    }

    bool ScriptRuntime::ReloadInstance(UUID entityId)
    {
        if (!IsInitialized()) return false;
        auto it = m_Instances.find(entityId);
        if (it == m_Instances.end()) return false;
        Instance &instance = it->second;

        const std::filesystem::path absolutePath = ResolvePath(instance.path);
        std::string loadError;
        if (!m_VM->LoadFileTable(absolutePath, instance.environmentRef, instance.callbacksRef, loadError))
        {
            LOG_ERROR("[Lua] Hot reload failed loading '{}' for entity {}: {}",
                      instance.path.generic_string(), static_cast<uint64_t>(entityId), loadError);
            return false;
        }

        Script::InvalidateFieldCache(absolutePath);
        ApplyEntityFields(entityId, instance);

        LOG_INFO("[Lua] Successfully reloaded script '{}' for entity {}",
                 instance.path.generic_string(), static_cast<uint64_t>(entityId));

        // Re-run initialization because executing a new chunk recreates its local state.
        if (!Invoke(entityId, instance, "on_create", 0.0f, false))
            return false;

        if (!Invoke(entityId, instance, "on_reload", 0.0f, false))
            return false;

        return true;
    }

    void ScriptRuntime::ReloadScript(const std::filesystem::path &scriptPath)
    {
        const std::filesystem::path target = ResolvePath(scriptPath);
        for (auto &[entityId, instance] : m_Instances)
        {
            if (ResolvePath(instance.path) == target)
            {
                ReloadInstance(entityId);
            }
        }
    }

    void ScriptRuntime::ProcessPendingReloads()
    {
        std::unordered_set<std::filesystem::path> toReload;
        {
            std::lock_guard<std::mutex> lock(m_ReloadMutex);
            if (m_PendingReloads.empty())
                return;

            toReload = std::move(m_PendingReloads);
            m_PendingReloads.clear();
        }

        for (const auto &path : toReload)
        {
            for (auto &[entityId, instance] : m_Instances)
            {
                if (ResolvePath(instance.path) == path)
                {
                    ReloadInstance(entityId);
                }
            }
        }
    }

    bool ScriptRuntime::Invoke(UUID entityId, Instance &instance, const char *callback, float deltaTime, bool hasDeltaTime)
    {
        if (!IsInitialized()) return false;
        return m_VM->InvokeTableCallback(
            instance.callbacksRef,
            callback,
            instance.path.generic_string() + " (entity " + std::to_string(static_cast<uint64_t>(entityId)) + ")",
            [&](lua_State *L)
            {
                lua::PushEntity(L, m_Scene, static_cast<uint64_t>(entityId));
                int argCount = 1;
                if (hasDeltaTime)
                {
                    lua_pushnumber(L, deltaTime);
                    ++argCount;
                }
                return argCount;
            });
    }

    void ScriptRuntime::CreatePendingInstances()
    {
        if (!m_Scene || !m_Scene->registry)
            return;

        std::vector<std::tuple<UUID, std::filesystem::path, AssetHandle>> toCreate;
        auto view = m_Scene->registry->view<LuaScriptComponent, IDComponent>();
        for (auto e : view)
        {
            const auto &idc = view.get<IDComponent>(e);
            const auto &script = view.get<LuaScriptComponent>(e);
            if (!m_Instances.contains(idc.uuid) && !script.scriptPath.empty())
                toCreate.emplace_back(idc.uuid, script.scriptPath, script.scriptHandle);
        }

        for (const auto &[id, path, handle] : toCreate)
            CreateInstance(id, path, handle);
    }

    void ScriptRuntime::InvokeNetworkEvent(const char *callback, uint32_t clientId, const std::string &clientName)
    {
        if (!IsInitialized() || !m_Scene || !callback)
            return;

        CreatePendingInstances();

        const std::vector<UUID> instanceIds = [&]()
        {
            std::vector<UUID> ids;
            ids.reserve(m_Instances.size());
            for (const auto &[id, instance] : m_Instances)
                ids.push_back(id);
            return ids;
        }();

        for (UUID entityId : instanceIds)
        {
            auto it = m_Instances.find(entityId);
            if (it == m_Instances.end())
                continue;

            Instance &instance = it->second;
            m_VM->InvokeTableCallback(
                instance.callbacksRef,
                callback,
                instance.path.generic_string(),
                [&](lua_State *L)
                {
                    lua::PushEntity(L, m_Scene, static_cast<uint64_t>(entityId));
                    lua_pushinteger(L, static_cast<lua_Integer>(clientId));
                    lua_pushlstring(L, clientName.data(), clientName.size());
                    return 3;
                });
        }
    }

    void ScriptRuntime::InvokeNetworkInput(UUID entityId, uint32_t clientId, float moveX, float moveY, uint16_t buttons, float yaw, float deltaTime)
    {
        if (!IsInitialized() || !m_Scene)
            return;

        auto it = m_Instances.find(entityId);
        if (it == m_Instances.end())
        {
            Entity entity = lua::ResolveEntity(m_Scene, static_cast<uint64_t>(entityId));
            if (!entity || !entity.HasComponent<LuaScriptComponent>())
                return;

            const auto &script = entity.GetComponent<LuaScriptComponent>();
            if (script.scriptPath.empty())
                return;

            CreateInstance(entityId, script.scriptPath, script.scriptHandle);
            it = m_Instances.find(entityId);
            if (it == m_Instances.end())
                return;
        }

        Instance &instance = it->second;
        m_VM->InvokeTableCallback(
            instance.callbacksRef,
            "on_network_input",
            instance.path.generic_string(),
            [&](lua_State *L)
            {
                lua::PushEntity(L, m_Scene, static_cast<uint64_t>(entityId));
                lua_pushinteger(L, static_cast<lua_Integer>(clientId));
                lua_pushnumber(L, moveX);
                lua_pushnumber(L, moveY);
                lua_pushinteger(L, static_cast<lua_Integer>(buttons));
                lua_pushnumber(L, yaw);
                lua_pushnumber(L, deltaTime);
                return 7;
            });
    }

    void ScriptRuntime::DestroyInstance(UUID entityId)
    {
        auto it = m_Instances.find(entityId);
        if (it == m_Instances.end()) return;
        Invoke(entityId, it->second, "on_destroy", 0.0f, false);
        if (m_VM)
        {
            m_VM->ReleaseRef(it->second.callbacksRef);
            m_VM->ReleaseRef(it->second.environmentRef);
        }
        m_Instances.erase(it);
        UnwatchUnusedFiles();
    }

    void ScriptRuntime::Update(float deltaTime)
    {
        ProcessPendingReloads();
        CreatePendingInstances();

        std::vector<UUID> failed;
        for (auto &[id, instance] : m_Instances)
        {
            Entity entity = lua::ResolveEntity(m_Scene, static_cast<uint64_t>(id));
            if (!entity || !entity.HasComponent<LuaScriptComponent>() || !Invoke(id, instance, "on_update", deltaTime, true))
                failed.push_back(id);
        }

        for (UUID id : failed)
            DestroyInstance(id);
    }

    void ScriptRuntime::FixedUpdate(float fixedDeltaTime)
    {
        std::vector<UUID> failed;
        for (auto &[id, instance] : m_Instances)
        {
            Entity entity = lua::ResolveEntity(m_Scene, static_cast<uint64_t>(id));
            if (!entity || !entity.HasComponent<LuaScriptComponent>() || !Invoke(id, instance, "on_fixed_update", fixedDeltaTime, true))
                failed.push_back(id);
        }

        for (UUID id : failed)
            DestroyInstance(id);
    }

    void ScriptRuntime::InvokeCollision(UUID entityId, UUID otherEntityId, const char *callback, const glm::vec3 &contactPoint, const glm::vec3 &contactNormal)
    {
        if (!IsInitialized() || !m_Scene || !callback)
            return;

        auto it = m_Instances.find(entityId);
        if (it == m_Instances.end())
            return;

        Instance &instance = it->second;
        m_VM->InvokeTableCallback(
            instance.callbacksRef,
            callback,
            instance.path.generic_string(),
            [&](lua_State *L)
            {
                lua::PushEntity(L, m_Scene, static_cast<uint64_t>(entityId));
                if (lua::ResolveEntity(m_Scene, static_cast<uint64_t>(otherEntityId)))
                    lua::PushEntity(L, m_Scene, static_cast<uint64_t>(otherEntityId));
                else
                    lua_pushnil(L);

                lua::PushVector(L, contactPoint);
                lua::PushVector(L, contactNormal);
                return 4;
            });
    }

    void ScriptRuntime::InvokeAnimNotify(UUID entityId, const char *callback, const std::string &notifyName, float deltaTime, float normalizedProgress, bool hasTickArgs)
    {
        if (!IsInitialized() || !m_Scene || !callback)
            return;

        auto it = m_Instances.find(entityId);
        if (it == m_Instances.end())
            return;

        Instance &instance = it->second;
        m_VM->InvokeTableCallback(
            instance.callbacksRef,
            callback,
            instance.path.generic_string(),
            [&](lua_State *L)
            {
                lua::PushEntity(L, m_Scene, static_cast<uint64_t>(entityId));
                lua_pushstring(L, notifyName.c_str());
                if (hasTickArgs)
                {
                    lua_pushnumber(L, static_cast<lua_Number>(deltaTime));
                    lua_pushnumber(L, static_cast<lua_Number>(normalizedProgress));
                    return 4;
                }
                return 2;
            });
    }

    bool ScriptRuntime::ExecuteSnippet(const std::string &code, std::string &outResult, std::string &outError)
    {
        if (!IsInitialized())
        {
            outResult.clear();
            outError = "Lua state is not initialized";
            return false;
        }
        return m_VM->ExecuteSnippet(code, outResult, outError);
    }

    void ScriptRuntime::ApplyEntityFields(UUID entityId, Instance &instance)
    {
        lua_State *state = GetState();
        if (!state || instance.callbacksRef == LUA_NOREF || instance.callbacksRef == LUA_REFNIL)
            return;

        LuaStackGuard guard(state);
        lua_rawgeti(state, LUA_REGISTRYINDEX, instance.callbacksRef);
        if (!lua_istable(state, -1))
            return;

        ExtractFieldDescriptorsFromTable(state, -1, instance.fields);

        Entity entity = lua::ResolveEntity(m_Scene, static_cast<uint64_t>(entityId));
        const LuaScriptComponent *comp = (entity && entity.HasComponent<LuaScriptComponent>())
            ? &entity.GetComponent<LuaScriptComponent>()
            : nullptr;

        for (const auto &desc : instance.fields)
        {
            LuaFieldValue resolved = desc.defaultValue;
            if (comp)
            {
                auto it = comp->fields.find(desc.name);
                if (it != comp->fields.end())
                {
                    const LuaFieldValue &overrideVal = it->second.value;
                    if (IsLuaFieldValueCompatible(desc.type, overrideVal))
                    {
                        resolved = ClampLuaFieldValue(desc, overrideVal);
                    }
                    else if (desc.type == ScriptFieldType::Float && std::holds_alternative<int32_t>(overrideVal))
                    {
                        resolved = ClampLuaFieldValue(desc, static_cast<float>(std::get<int32_t>(overrideVal)));
                    }
                    else if (desc.type == ScriptFieldType::Int && std::holds_alternative<float>(overrideVal))
                    {
                        resolved = ClampLuaFieldValue(desc, static_cast<int32_t>(std::get<float>(overrideVal)));
                    }
                }
            }

            PushLuaFieldValue(state, m_Scene, desc.type, resolved);
            lua_setfield(state, -2, desc.name.c_str());
        }
    }

    bool ScriptRuntime::SetFieldValue(UUID entityId, const std::string &fieldName, const LuaFieldValue &value)
    {
        lua_State *state = GetState();
        if (!state)
            return false;

        auto it = m_Instances.find(entityId);
        if (it == m_Instances.end() || it->second.callbacksRef == LUA_NOREF || it->second.callbacksRef == LUA_REFNIL)
            return false;

        const LuaFieldDesc *desc = nullptr;
        for (const auto &f : it->second.fields)
        {
            if (f.name == fieldName)
            {
                desc = &f;
                break;
            }
        }
        if (!desc || !IsLuaFieldValueCompatible(desc->type, value))
            return false;

        const LuaFieldValue clamped = ClampLuaFieldValue(*desc, value);
        LuaStackGuard guard(state);
        lua_rawgeti(state, LUA_REGISTRYINDEX, it->second.callbacksRef);
        if (lua_istable(state, -1))
        {
            PushLuaFieldValue(state, m_Scene, desc->type, clamped);
            lua_setfield(state, -2, fieldName.c_str());
        }
        return true;
    }

    bool ScriptRuntime::GetFieldValue(UUID entityId, const std::string &fieldName, LuaFieldValue &outValue) const
    {
        lua_State *state = GetState();
        if (!state)
            return false;

        auto it = m_Instances.find(entityId);
        if (it == m_Instances.end() || it->second.callbacksRef == LUA_NOREF || it->second.callbacksRef == LUA_REFNIL)
            return false;

        const LuaFieldDesc *desc = nullptr;
        for (const auto &f : it->second.fields)
        {
            if (f.name == fieldName)
            {
                desc = &f;
                break;
            }
        }
        if (!desc)
            return false;

        LuaStackGuard guard(state);
        lua_rawgeti(state, LUA_REGISTRYINDEX, it->second.callbacksRef);
        bool ok = false;
        if (lua_istable(state, -1))
        {
            lua_getfield(state, -1, fieldName.c_str());
            ok = ReadLuaFieldValue(state, -1, desc->type, outValue);
        }
        return ok;
    }

    const std::vector<LuaFieldDesc> *ScriptRuntime::GetInstanceFields(UUID entityId) const
    {
        auto it = m_Instances.find(entityId);
        if (it == m_Instances.end())
            return nullptr;
        return &it->second.fields;
    }
}
