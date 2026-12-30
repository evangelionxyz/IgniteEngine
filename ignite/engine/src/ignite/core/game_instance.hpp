// Copyright (c) 2026 Evangelion Manuhutu

#pragma once
#ifndef IGN_GAME_INSTANCE_HPP
#define IGN_GAME_INSTANCE_HPP

#include "ignite/core/base.hpp"
#include "ignite/core/asset_types.hpp"

#include <cstdint>
#include <functional>
#include <mutex>
#include <string>
#include <unordered_map>
#include <variant>

namespace ignite
{
    class IGN_API PersistentGameStore
    {
    public:
        static PersistentGameStore &Get();

        void SetString(const std::string &key, const std::string &value);
        std::string GetString(const std::string &key, const std::string &defaultValue = "") const;

        void SetInt(const std::string &key, int64_t value);
        int64_t GetInt(const std::string &key, int64_t defaultValue = 0) const;

        void SetFloat(const std::string &key, double value);
        double GetFloat(const std::string &key, double defaultValue = 0.0) const;

        void SetBool(const std::string &key, bool value);
        bool GetBool(const std::string &key, bool defaultValue = false) const;

        bool HasKey(const std::string &key) const;
        void RemoveKey(const std::string &key);
        void Clear();

        std::string ToJson() const;
        bool FromJson(const std::string &json);

    private:
        PersistentGameStore() = default;
        using Value = std::variant<std::string, int64_t, double, bool>;
        mutable std::mutex m_Mutex;
        std::unordered_map<std::string, Value> m_Values;
    };

    class IGN_API GameInstanceRuntime
    {
    public:
        using InitFn = std::function<void(const std::string &className)>;
        using SceneHookFn = std::function<void(AssetHandle sceneHandle)>;
        using ShutdownFn = std::function<void()>;

        static GameInstanceRuntime &Get();

        void RegisterLifecycleCallbacks(InitFn onInit, SceneHookFn onBeforeUnload, SceneHookFn onAfterLoad, ShutdownFn onShutdown);
        void ClearLifecycleCallbacks();

        void NotifyInit(const std::string &className);
        void NotifyBeforeSceneUnload(AssetHandle nextScene);
        void NotifyAfterSceneLoad(AssetHandle activeScene);
        void NotifyShutdown();

        bool IsInitialized() const { return m_Initialized; }
        const std::string &GetClassName() const { return m_ClassName; }
        AssetHandle GetCurrentSceneHandle() const { return m_CurrentScene; }
        uint32_t GetTransitionCount() const { return m_TransitionCount; }
        void ResetCounters();

    private:
        GameInstanceRuntime() = default;
        mutable std::mutex m_Mutex;
        bool m_Initialized = false;
        std::string m_ClassName;
        AssetHandle m_CurrentScene = AssetHandle(0);
        uint32_t m_TransitionCount = 0;

        InitFn m_OnInit;
        SceneHookFn m_OnBeforeUnload;
        SceneHookFn m_OnAfterLoad;
        ShutdownFn m_OnShutdown;
    };
}

#endif
