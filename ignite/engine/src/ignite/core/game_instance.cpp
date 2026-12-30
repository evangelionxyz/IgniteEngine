// Copyright (c) 2026 Evangelion Manuhutu

#include "ignite_pch.hpp"
#include "game_instance.hpp"

#include <nlohmann/json.hpp>

namespace ignite
{
    PersistentGameStore &PersistentGameStore::Get()
    {
        static PersistentGameStore s_Instance;
        return s_Instance;
    }

    void PersistentGameStore::SetString(const std::string &key, const std::string &value)
    {
        std::lock_guard<std::mutex> lock(m_Mutex);
        m_Values[key] = value;
    }

    std::string PersistentGameStore::GetString(const std::string &key, const std::string &defaultValue) const
    {
        std::lock_guard<std::mutex> lock(m_Mutex);
        auto it = m_Values.find(key);
        if (it == m_Values.end()) return defaultValue;
        if (const auto *s = std::get_if<std::string>(&it->second)) return *s;
        return defaultValue;
    }

    void PersistentGameStore::SetInt(const std::string &key, int64_t value)
    {
        std::lock_guard<std::mutex> lock(m_Mutex);
        m_Values[key] = value;
    }

    int64_t PersistentGameStore::GetInt(const std::string &key, int64_t defaultValue) const
    {
        std::lock_guard<std::mutex> lock(m_Mutex);
        auto it = m_Values.find(key);
        if (it == m_Values.end()) return defaultValue;
        if (const auto *v = std::get_if<int64_t>(&it->second)) return *v;
        if (const auto *d = std::get_if<double>(&it->second)) return static_cast<int64_t>(*d);
        return defaultValue;
    }

    void PersistentGameStore::SetFloat(const std::string &key, double value)
    {
        std::lock_guard<std::mutex> lock(m_Mutex);
        m_Values[key] = value;
    }

    double PersistentGameStore::GetFloat(const std::string &key, double defaultValue) const
    {
        std::lock_guard<std::mutex> lock(m_Mutex);
        auto it = m_Values.find(key);
        if (it == m_Values.end()) return defaultValue;
        if (const auto *v = std::get_if<double>(&it->second)) return *v;
        if (const auto *i = std::get_if<int64_t>(&it->second)) return static_cast<double>(*i);
        return defaultValue;
    }

    void PersistentGameStore::SetBool(const std::string &key, bool value)
    {
        std::lock_guard<std::mutex> lock(m_Mutex);
        m_Values[key] = value;
    }

    bool PersistentGameStore::GetBool(const std::string &key, bool defaultValue) const
    {
        std::lock_guard<std::mutex> lock(m_Mutex);
        auto it = m_Values.find(key);
        if (it == m_Values.end()) return defaultValue;
        if (const auto *v = std::get_if<bool>(&it->second)) return *v;
        return defaultValue;
    }

    bool PersistentGameStore::HasKey(const std::string &key) const
    {
        std::lock_guard<std::mutex> lock(m_Mutex);
        return m_Values.contains(key);
    }

    void PersistentGameStore::RemoveKey(const std::string &key)
    {
        std::lock_guard<std::mutex> lock(m_Mutex);
        m_Values.erase(key);
    }

    void PersistentGameStore::Clear()
    {
        std::lock_guard<std::mutex> lock(m_Mutex);
        m_Values.clear();
    }

    std::string PersistentGameStore::ToJson() const
    {
        std::lock_guard<std::mutex> lock(m_Mutex);
        nlohmann::json obj = nlohmann::json::object();
        for (const auto &[k, val] : m_Values)
        {
            if (const auto *s = std::get_if<std::string>(&val))
                obj[k] = { { "t", "s" }, { "v", *s } };
            else if (const auto *i = std::get_if<int64_t>(&val))
                obj[k] = { { "t", "i" }, { "v", *i } };
            else if (const auto *d = std::get_if<double>(&val))
                obj[k] = { { "t", "f" }, { "v", *d } };
            else if (const auto *b = std::get_if<bool>(&val))
                obj[k] = { { "t", "b" }, { "v", *b } };
        }
        return obj.dump();
    }

    bool PersistentGameStore::FromJson(const std::string &json)
    {
        try
        {
            const nlohmann::json obj = nlohmann::json::parse(json);
            if (!obj.is_object())
                return false;
            std::lock_guard<std::mutex> lock(m_Mutex);
            m_Values.clear();
            for (auto &[k, entry] : obj.items())
            {
                if (!entry.is_object() || !entry.contains("t") || !entry.contains("v"))
                    continue;
                const std::string t = entry["t"].get<std::string>();
                if (t == "s" && entry["v"].is_string()) m_Values[k] = entry["v"].get<std::string>();
                else if (t == "i" && entry["v"].is_number_integer()) m_Values[k] = entry["v"].get<int64_t>();
                else if (t == "f" && entry["v"].is_number()) m_Values[k] = entry["v"].get<double>();
                else if (t == "b" && entry["v"].is_boolean()) m_Values[k] = entry["v"].get<bool>();
            }
            return true;
        }
        catch (...)
        {
            return false;
        }
    }

    GameInstanceRuntime &GameInstanceRuntime::Get()
    {
        static GameInstanceRuntime s_Instance;
        return s_Instance;
    }

    void GameInstanceRuntime::RegisterLifecycleCallbacks(InitFn onInit, SceneHookFn onBeforeUnload, SceneHookFn onAfterLoad, ShutdownFn onShutdown)
    {
        std::lock_guard<std::mutex> lock(m_Mutex);
        m_OnInit = std::move(onInit);
        m_OnBeforeUnload = std::move(onBeforeUnload);
        m_OnAfterLoad = std::move(onAfterLoad);
        m_OnShutdown = std::move(onShutdown);
    }

    void GameInstanceRuntime::ClearLifecycleCallbacks()
    {
        std::lock_guard<std::mutex> lock(m_Mutex);
        m_OnInit = nullptr;
        m_OnBeforeUnload = nullptr;
        m_OnAfterLoad = nullptr;
        m_OnShutdown = nullptr;
    }

    void GameInstanceRuntime::NotifyInit(const std::string &className)
    {
        InitFn cb;
        {
            std::lock_guard<std::mutex> lock(m_Mutex);
            m_Initialized = true;
            m_ClassName = className;
            cb = m_OnInit;
        }
        if (cb) cb(className);
    }

    void GameInstanceRuntime::NotifyBeforeSceneUnload(AssetHandle nextScene)
    {
        SceneHookFn cb;
        {
            std::lock_guard<std::mutex> lock(m_Mutex);
            cb = m_OnBeforeUnload;
        }
        if (cb) cb(nextScene);
    }

    void GameInstanceRuntime::NotifyAfterSceneLoad(AssetHandle activeScene)
    {
        SceneHookFn cb;
        {
            std::lock_guard<std::mutex> lock(m_Mutex);
            m_CurrentScene = activeScene;
            ++m_TransitionCount;
            cb = m_OnAfterLoad;
        }
        if (cb) cb(activeScene);
    }

    void GameInstanceRuntime::NotifyShutdown()
    {
        ShutdownFn cb;
        {
            std::lock_guard<std::mutex> lock(m_Mutex);
            m_Initialized = false;
            cb = m_OnShutdown;
        }
        if (cb) cb();
    }

    void GameInstanceRuntime::ResetCounters()
    {
        std::lock_guard<std::mutex> lock(m_Mutex);
        m_Initialized = false;
        m_ClassName.clear();
        m_CurrentScene = AssetHandle(0);
        m_TransitionCount = 0;
    }
}
