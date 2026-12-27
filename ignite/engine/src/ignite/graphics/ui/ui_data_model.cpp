// Copyright (c) 2026 Evangelion Manuhutu

#include "ignite_pch.hpp"

#include "ui_data_model.hpp"

#include <RmlUi/Core/Context.h>
#include <RmlUi/Core/DataModelHandle.h>
#include <RmlUi/Core/Event.h>

namespace ignite
{
    bool UIDataModelManager::CreateModel(const std::string &modelName, Rml::Context *ctx)
    {
        if (modelName.empty())
            return false;

        if (ctx)
            m_ActiveContext = ctx;

        auto &rec = m_Models[modelName];
        rec.name = modelName;
        if (m_ActiveContext)
            EnsureModelBound(rec, m_ActiveContext);
        return true;
    }

    void UIDataModelManager::RemoveModel(const std::string &modelName)
    {
        auto it = m_Models.find(modelName);
        if (it == m_Models.end())
            return;

        if (it->second.boundContext)
        {
            it->second.boundContext->RemoveDataModel(modelName);
        }
        m_Models.erase(it);
    }

    void UIDataModelManager::ClearAll()
    {
        for (auto &[name, rec] : m_Models)
        {
            if (rec.boundContext)
                rec.boundContext->RemoveDataModel(name);
        }
        m_Models.clear();
        m_ArrayRegisteredContexts.clear();
    }

    void UIDataModelManager::BindToContext(Rml::Context *ctx)
    {
        m_ActiveContext = ctx;
        if (!ctx)
            return;

        for (auto &[_, rec] : m_Models)
        {
            EnsureModelBound(rec, ctx);
        }
    }

    void UIDataModelManager::UnbindContext(Rml::Context *ctx)
    {
        if (!ctx)
            return;

        m_ArrayRegisteredContexts.erase(ctx);
        for (auto &[_, rec] : m_Models)
        {
            if (rec.boundContext == ctx)
            {
                rec.boundContext = nullptr;
                rec.handle = Rml::DataModelHandle{};
                rec.constructor = Rml::DataModelConstructor{};
                rec.boundScalars.clear();
                rec.boundLists.clear();
                rec.boundEvents.clear();
                rec.arrayRegistered = false;
            }
        }
        if (m_ActiveContext == ctx)
            m_ActiveContext = nullptr;
    }

    void UIDataModelManager::EnsureModelBound(ModelRecord &rec, Rml::Context *ctx)
    {
        if (!ctx)
            return;

        if (rec.boundContext == ctx && rec.handle)
            return;

        if (rec.boundContext && rec.boundContext != ctx)
        {
            rec.boundContext->RemoveDataModel(rec.name);
        }

        rec.boundContext = nullptr;
        rec.handle = Rml::DataModelHandle{};
        rec.constructor = Rml::DataModelConstructor{};
        rec.boundScalars.clear();
        rec.boundLists.clear();
        rec.boundEvents.clear();
        rec.arrayRegistered = false;

        Rml::DataModelConstructor ctor = ctx->CreateDataModel(rec.name, nullptr, true);
        if (!ctor)
        {
            // Model name already exists on this context; reopen it to bind updates.
            ctor = ctx->GetDataModel(rec.name);
        }
        if (!ctor)
            return;

        if (!m_ArrayRegisteredContexts.contains(ctx))
        {
            ctor.RegisterArray<std::vector<Rml::String>>();
            m_ArrayRegisteredContexts.insert(ctx);
        }

        rec.boundContext = ctx;
        rec.constructor = ctor;
        rec.handle = ctor.GetModelHandle();
        rec.arrayRegistered = true;

        for (const auto &[k, _] : rec.scalars)
            EnsureScalarBound(rec, k);
        for (const auto &[k, _] : rec.stringLists)
            EnsureListBound(rec, k);
        for (const auto &[k, _] : rec.events)
            EnsureEventBound(rec, k);

        if (rec.handle)
            rec.handle.DirtyAllVariables();
    }

    void UIDataModelManager::EnsureScalarBound(ModelRecord &rec, const std::string &key)
    {
        if (!rec.boundContext || !rec.constructor || rec.boundScalars.contains(key))
            return;

        const std::string modelName = rec.name;
        rec.constructor.BindFunc(
            key,
            [this, modelName, key](Rml::Variant &outVal)
            {
                auto mit = m_Models.find(modelName);
                if (mit == m_Models.end())
                    return;
                auto vit = mit->second.scalars.find(key);
                if (vit != mit->second.scalars.end())
                    outVal = vit->second;
            },
            [this, modelName, key](const Rml::Variant &inVal)
            {
                auto mit = m_Models.find(modelName);
                if (mit == m_Models.end())
                    return;
                mit->second.scalars[key] = inVal;
                if (mit->second.handle)
                    mit->second.handle.DirtyVariable(key);
            });
        rec.boundScalars.insert(key);
    }

    void UIDataModelManager::EnsureListBound(ModelRecord &rec, const std::string &key)
    {
        if (!rec.boundContext || !rec.constructor || rec.boundLists.contains(key))
            return;

        auto &vec = rec.stringLists[key];
        rec.constructor.Bind(key, &vec);
        rec.boundLists.insert(key);
    }

    void UIDataModelManager::EnsureEventBound(ModelRecord &rec, const std::string &eventName)
    {
        if (!rec.boundContext || !rec.constructor || rec.boundEvents.contains(eventName))
            return;

        const std::string modelName = rec.name;
        rec.constructor.BindEventCallback(
            eventName,
            [this, modelName, eventName](Rml::DataModelHandle, Rml::Event &, const Rml::VariantList &args)
            {
                EventCallback cb;
                {
                    auto mit = m_Models.find(modelName);
                    if (mit == m_Models.end())
                        return;
                    auto eit = mit->second.events.find(eventName);
                    if (eit == mit->second.events.end() || !eit->second)
                        return;
                    cb = eit->second;
                }

                std::vector<std::string> strArgs;
                strArgs.reserve(args.size());
                for (const Rml::Variant &v : args)
                {
                    strArgs.push_back(v.Get<Rml::String>(Rml::String{}));
                }
                cb(strArgs);
            });
        rec.boundEvents.insert(eventName);
    }

    void UIDataModelManager::SetString(const std::string &modelName, const std::string &key, const std::string &value)
    {
        if (modelName.empty() || key.empty())
            return;
        auto &rec = m_Models[modelName];
        rec.name = modelName;
        rec.scalars[key] = Rml::Variant(Rml::String(value));
        if (m_ActiveContext)
            EnsureModelBound(rec, m_ActiveContext);
        EnsureScalarBound(rec, key);
        if (rec.handle)
            rec.handle.DirtyVariable(key);
    }

    void UIDataModelManager::SetInt(const std::string &modelName, const std::string &key, int64_t value)
    {
        if (modelName.empty() || key.empty())
            return;
        auto &rec = m_Models[modelName];
        rec.name = modelName;
        rec.scalars[key] = Rml::Variant(static_cast<int>(value));
        if (m_ActiveContext)
            EnsureModelBound(rec, m_ActiveContext);
        EnsureScalarBound(rec, key);
        if (rec.handle)
            rec.handle.DirtyVariable(key);
    }

    void UIDataModelManager::SetFloat(const std::string &modelName, const std::string &key, double value)
    {
        if (modelName.empty() || key.empty())
            return;
        auto &rec = m_Models[modelName];
        rec.name = modelName;
        rec.scalars[key] = Rml::Variant(value);
        if (m_ActiveContext)
            EnsureModelBound(rec, m_ActiveContext);
        EnsureScalarBound(rec, key);
        if (rec.handle)
            rec.handle.DirtyVariable(key);
    }

    void UIDataModelManager::SetBool(const std::string &modelName, const std::string &key, bool value)
    {
        if (modelName.empty() || key.empty())
            return;
        auto &rec = m_Models[modelName];
        rec.name = modelName;
        rec.scalars[key] = Rml::Variant(value);
        if (m_ActiveContext)
            EnsureModelBound(rec, m_ActiveContext);
        EnsureScalarBound(rec, key);
        if (rec.handle)
            rec.handle.DirtyVariable(key);
    }

    void UIDataModelManager::SetStringList(const std::string &modelName, const std::string &key, const std::vector<std::string> &items)
    {
        if (modelName.empty() || key.empty())
            return;
        auto &rec = m_Models[modelName];
        rec.name = modelName;
        auto &dst = rec.stringLists[key];
        dst.clear();
        dst.reserve(items.size());
        for (const std::string &s : items)
            dst.emplace_back(s);

        if (m_ActiveContext)
            EnsureModelBound(rec, m_ActiveContext);
        EnsureListBound(rec, key);
        if (rec.handle)
            rec.handle.DirtyVariable(key);
    }

    bool UIDataModelManager::GetVariant(const std::string &modelName, const std::string &key, Rml::Variant &outValue) const
    {
        auto mit = m_Models.find(modelName);
        if (mit == m_Models.end())
            return false;
        auto vit = mit->second.scalars.find(key);
        if (vit == mit->second.scalars.end())
            return false;
        outValue = vit->second;
        return true;
    }

    void UIDataModelManager::SetEventCallback(const std::string &modelName, const std::string &eventName, EventCallback callback)
    {
        if (modelName.empty() || eventName.empty())
            return;
        auto &rec = m_Models[modelName];
        rec.name = modelName;
        rec.events[eventName] = std::move(callback);
        if (m_ActiveContext)
            EnsureModelBound(rec, m_ActiveContext);
        EnsureEventBound(rec, eventName);
    }
}
