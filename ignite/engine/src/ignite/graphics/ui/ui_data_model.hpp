// Copyright (c) 2026 Evangelion Manuhutu

#pragma once
#ifndef IGN_UI_DATA_MODEL_HPP
#define IGN_UI_DATA_MODEL_HPP

#include "ignite/core/base.hpp"

#include <RmlUi/Core/DataModelHandle.h>
#include <RmlUi/Core/Variant.h>

#include <cstdint>
#include <functional>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace Rml
{
    class Context;
}

namespace ignite
{
    /// Manages named dynamic RmlUi data models (`data-model`, `{{var}}`, `data-if`,
    /// `data-for`, and `data-event-click`) so C++, Lua, and C# scripts can bind state
    /// declaratively and automatically rebind when the primary Rml::Context changes.
    class IGN_API UIDataModelManager
    {
    public:
        using EventCallback = std::function<void(const std::vector<std::string> &args)>;

        UIDataModelManager() = default;
        ~UIDataModelManager() = default;

        bool CreateModel(const std::string &modelName, Rml::Context *ctx);
        void RemoveModel(const std::string &modelName);
        void ClearAll();

        void BindToContext(Rml::Context *ctx);
        void UnbindContext(Rml::Context *ctx);

        void SetString(const std::string &modelName, const std::string &key, const std::string &value);
        void SetInt(const std::string &modelName, const std::string &key, int64_t value);
        void SetFloat(const std::string &modelName, const std::string &key, double value);
        void SetBool(const std::string &modelName, const std::string &key, bool value);
        void SetStringList(const std::string &modelName, const std::string &key, const std::vector<std::string> &items);
        bool GetVariant(const std::string &modelName, const std::string &key, Rml::Variant &outValue) const;
        void SetEventCallback(const std::string &modelName, const std::string &eventName, EventCallback callback);

        bool HasModel(const std::string &modelName) const { return m_Models.contains(modelName); }

    private:
        struct ModelRecord
        {
            std::string name;
            std::unordered_map<std::string, Rml::Variant> scalars;
            std::unordered_map<std::string, std::vector<Rml::String>> stringLists;
            std::unordered_map<std::string, EventCallback> events;

            Rml::Context *boundContext = nullptr;
            Rml::DataModelHandle handle;
            Rml::DataModelConstructor constructor;
            std::unordered_set<std::string> boundScalars;
            std::unordered_set<std::string> boundLists;
            std::unordered_set<std::string> boundEvents;
            bool arrayRegistered = false;
        };

        void EnsureModelBound(ModelRecord &rec, Rml::Context *ctx);
        void EnsureScalarBound(ModelRecord &rec, const std::string &key);
        void EnsureListBound(ModelRecord &rec, const std::string &key);
        void EnsureEventBound(ModelRecord &rec, const std::string &eventName);

        Rml::Context *m_ActiveContext = nullptr;
        std::unordered_map<std::string, ModelRecord> m_Models;
        std::unordered_set<Rml::Context *> m_ArrayRegisteredContexts;
    };
}

#endif
