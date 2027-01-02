// Copyright (c) 2026 Evangelion Manuhutu

#include "ignite_pch.hpp"

#include "widget_canvas.hpp"

#include "ignite/core/application.hpp"
#include "ignite/graphics/ui/game_ui_system.hpp"
#include "ignite/graphics/ui/rmlui_nri_backend.hpp"
#include "ignite/serializer/serializer.hpp"

#include <RmlUi/Core/Element.h>
#include <RmlUi/Core/ElementDocument.h>
#include <RmlUi/Core/Event.h>
#include <RmlUi/Core/EventListener.h>
#include <RmlUi/Core/Property.h>
#include <RmlUi/Core/PropertyIdSet.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <optional>
#include <sstream>
#include <thread>
#include <unordered_map>

namespace ignite
{
    namespace
    {
        void SerializeWidgetCanvasToSerializer(
            const std::string &canvasName,
            bool enabled,
            bool blocksWidgetsBelow,
            const std::string &rmlDocumentPath,
            const std::string &rmlSource,
            const std::string &rmlStyleSheet,
            WidgetScaleMode scaleMode,
            const glm::uvec2 &referenceResolution,
            float matchWidthOrHeight,
            float minUiScale,
            float maxUiScale,
            const std::vector<WidgetChildEntry> &childWidgets,
            Serializer &sr)
        {
            sr.BeginMap();
            sr.BeginMap("Widget");
            sr.AddKeyValue("Version", Application::GetVersion());
            sr.AddKeyValue("Name", canvasName);
            sr.AddKeyValue("Enabled", enabled);
            sr.AddKeyValue("BlocksWidgetsBelow", blocksWidgetsBelow);
            sr.AddKeyValue("ScaleMode", static_cast<int>(scaleMode));
            sr.AddKeyValue("ReferenceResolution", glm::vec2(static_cast<float>(referenceResolution.x), static_cast<float>(referenceResolution.y)));
            sr.AddKeyValue("MatchWidthOrHeight", matchWidthOrHeight);
            sr.AddKeyValue("MinUiScale", minUiScale);
            sr.AddKeyValue("MaxUiScale", maxUiScale);
            if (!rmlDocumentPath.empty())
                sr.AddKeyValue("RmlDocumentPath", rmlDocumentPath);
            if (!rmlSource.empty())
                sr.AddKeyValue("RmlSource", rmlSource);
            if (!rmlStyleSheet.empty())
                sr.AddKeyValue("RmlStyleSheet", rmlStyleSheet);

            sr.BeginSequence("ChildWidgets");
            for (const WidgetChildEntry &child : childWidgets)
            {
                sr.BeginMap();
                sr.AddKeyValue("Handle", static_cast<uint64_t>(child.handle));
                sr.AddKeyValue("Enabled", child.enabled);
                sr.AddKeyValue("BlockWidgetsBelow", child.blockWidgetsBelow);
                sr.EndMap();
            }
            sr.EndSequence();

            sr.EndMap();
            sr.EndMap();
        }

        void DeserializeWidgetCanvasNode(
            const JsonNode &widgetNode,
            std::string &outName,
            bool &outEnabled,
            bool &outBlocksWidgetsBelow,
            std::string &outRmlDocumentPath,
            std::string &outRmlSource,
            std::string &outRmlStyleSheet,
            WidgetScaleMode &outScaleMode,
            glm::uvec2 &outReferenceResolution,
            float &outMatchWidthOrHeight,
            float &outMinUiScale,
            float &outMaxUiScale,
            std::vector<WidgetChildEntry> &outChildWidgets)
        {
            outChildWidgets.clear();
            outRmlDocumentPath.clear();
            outRmlSource.clear();
            outRmlStyleSheet.clear();
            outScaleMode = WidgetScaleMode::ScaleToReferenceResolution;
            outReferenceResolution = { 1920, 1080 };
            outMatchWidthOrHeight = 0.5f;
            outMinUiScale = 0.85f;
            outMaxUiScale = 2.0f;

            if (widgetNode["Name"]) outName = widgetNode["Name"].as<std::string>();
            if (widgetNode["Enabled"]) outEnabled = widgetNode["Enabled"].as<bool>();
            if (widgetNode["BlocksWidgetsBelow"]) outBlocksWidgetsBelow = widgetNode["BlocksWidgetsBelow"].as<bool>();
            if (widgetNode["ScaleMode"]) outScaleMode = static_cast<WidgetScaleMode>(std::clamp(widgetNode["ScaleMode"].as<int>(), 0, 2));
            if (widgetNode["ReferenceResolution"])
            {
                const glm::vec2 refRes = widgetNode["ReferenceResolution"].as<glm::vec2>();
                outReferenceResolution = {
                    static_cast<uint32_t>(std::max(1.0f, refRes.x)),
                    static_cast<uint32_t>(std::max(1.0f, refRes.y))
                };
            }
            if (widgetNode["MatchWidthOrHeight"])
                outMatchWidthOrHeight = std::clamp(widgetNode["MatchWidthOrHeight"].as<float>(), 0.0f, 1.0f);
            if (widgetNode["MinUiScale"])
                outMinUiScale = std::clamp(widgetNode["MinUiScale"].as<float>(), 0.25f, 4.0f);
            if (widgetNode["MaxUiScale"])
                outMaxUiScale = std::clamp(widgetNode["MaxUiScale"].as<float>(), outMinUiScale, 4.0f);
            if (widgetNode["RmlDocumentPath"]) outRmlDocumentPath = widgetNode["RmlDocumentPath"].as<std::string>();
            if (widgetNode["RmlSource"]) outRmlSource = widgetNode["RmlSource"].as<std::string>();
            if (widgetNode["RmlStyleSheet"]) outRmlStyleSheet = widgetNode["RmlStyleSheet"].as<std::string>();

            if (JsonNode childrenNode = widgetNode["ChildWidgets"]; childrenNode && childrenNode.IsSequence())
            {
                for (const JsonNode &childNode : childrenNode)
                {
                    WidgetChildEntry child;
                    if (childNode["Handle"]) child.handle = AssetHandle(childNode["Handle"].as<uint64_t>());
                    if (childNode["Enabled"]) child.enabled = childNode["Enabled"].as<bool>();
                    if (childNode["BlockWidgetsBelow"]) child.blockWidgetsBelow = childNode["BlockWidgetsBelow"].as<bool>();
                    outChildWidgets.push_back(child);
                }
            }
        }

        static const char *DomEventTypeToRmlEventName(WidgetDomEventType type)
        {
            switch (type)
            {
            case WidgetDomEventType::Click:      return "click";
            case WidgetDomEventType::Pressed:    return "mousedown";
            case WidgetDomEventType::Released:   return "mouseup";
            case WidgetDomEventType::HoverEnter: return "mouseover";
            case WidgetDomEventType::HoverExit:  return "mouseout";
            case WidgetDomEventType::Change:     return "change";
            case WidgetDomEventType::Submit:     return "submit";
            default:                             return "click";
            }
        }

        static bool TryParseRmlEventName(const std::string &eventName, WidgetDomEventType &outType)
        {
            if (eventName == "click")          { outType = WidgetDomEventType::Click; return true; }
            if (eventName == "mousedown")      { outType = WidgetDomEventType::Pressed; return true; }
            if (eventName == "mouseup")        { outType = WidgetDomEventType::Released; return true; }
            if (eventName == "mouseover")      { outType = WidgetDomEventType::HoverEnter; return true; }
            if (eventName == "mouseout")       { outType = WidgetDomEventType::HoverExit; return true; }
            if (eventName == "change")         { outType = WidgetDomEventType::Change; return true; }
            if (eventName == "submit")         { outType = WidgetDomEventType::Submit; return true; }
            return false;
        }

        static std::string EscapeXmlText(const std::string &text)
        {
            std::string out;
            out.reserve(text.size() + 16);
            for (char ch : text)
            {
                switch (ch)
                {
                case '&': out += "&amp;"; break;
                case '<': out += "&lt;"; break;
                case '>': out += "&gt;"; break;
                default:  out.push_back(ch); break;
                }
            }
            return out;
        }

        static std::string UnescapeXmlText(std::string text)
        {
            auto replaceAll = [](std::string &str, const char *from, const char *to)
            {
                size_t pos = 0;
                const size_t fromLen = std::strlen(from);
                const size_t toLen = std::strlen(to);
                while ((pos = str.find(from, pos)) != std::string::npos)
                {
                    str.replace(pos, fromLen, to);
                    pos += toLen;
                }
            };
            replaceAll(text, "&lt;", "<");
            replaceAll(text, "&gt;", ">");
            replaceAll(text, "&amp;", "&");
            return text;
        }

        static std::string FormatRgbaCss(const glm::vec4 &c)
        {
            const int r = std::clamp(static_cast<int>(std::lround(c.r * 255.0f)), 0, 255);
            const int g = std::clamp(static_cast<int>(std::lround(c.g * 255.0f)), 0, 255);
            const int b = std::clamp(static_cast<int>(std::lround(c.b * 255.0f)), 0, 255);
            const int a = std::clamp(static_cast<int>(std::lround(c.a * 255.0f)), 0, 255);
            char buf[64];
            std::snprintf(buf, sizeof(buf), "rgba(%d, %d, %d, %d)", r, g, b, a);
            return buf;
        }

        static glm::vec4 ColourbToVec4(const Rml::Colourb &c)
        {
            return glm::vec4(
                static_cast<float>(c.red) / 255.0f,
                static_cast<float>(c.green) / 255.0f,
                static_cast<float>(c.blue) / 255.0f,
                static_cast<float>(c.alpha) / 255.0f);
        }

        static void ParseRmlElementIdsFromMarkup(const std::string &markup, std::unordered_set<std::string> &outIds)
        {
            outIds.clear();
            size_t pos = 0;
            while (pos < markup.size())
            {
                const size_t idPos = markup.find("id", pos);
                if (idPos == std::string::npos)
                    break;

                if (idPos > 0)
                {
                    const unsigned char prev = static_cast<unsigned char>(markup[idPos - 1]);
                    if (std::isalnum(prev) || prev == '_' || prev == '-')
                    {
                        pos = idPos + 2;
                        continue;
                    }
                }

                size_t cur = idPos + 2;
                while (cur < markup.size() && std::isspace(static_cast<unsigned char>(markup[cur])))
                    ++cur;

                if (cur >= markup.size() || markup[cur] != '=')
                {
                    pos = idPos + 2;
                    continue;
                }
                ++cur;

                while (cur < markup.size() && std::isspace(static_cast<unsigned char>(markup[cur])))
                    ++cur;

                if (cur >= markup.size() || (markup[cur] != '"' && markup[cur] != '\''))
                {
                    pos = idPos + 2;
                    continue;
                }

                const char quote = markup[cur++];
                const size_t endQuote = markup.find(quote, cur);
                if (endQuote == std::string::npos)
                    break;

                if (endQuote > cur)
                    outIds.insert(markup.substr(cur, endQuote - cur));

                pos = endQuote + 1;
            }
        }
    }

    struct WidgetCanvas::RmlDomBridgeState
    {
        struct DomKey
        {
            std::string elementId;
            WidgetDomEventType eventType = WidgetDomEventType::Click;

            bool operator==(const DomKey &other) const noexcept
            {
                return elementId == other.elementId && eventType == other.eventType;
            }
        };

        struct DomKeyHash
        {
            size_t operator()(const DomKey &k) const noexcept
            {
                size_t h = std::hash<std::string>{}(k.elementId);
                h ^= std::hash<uint8_t>{}(static_cast<uint8_t>(k.eventType)) + 0x9e3779b9 + (h << 6) + (h >> 2);
                return h;
            }
        };

        struct PendingElementMutations
        {
            std::optional<std::string> innerRml;
            std::vector<std::pair<std::string, std::string>> styles;
            std::vector<std::pair<std::string, std::string>> attributes;
            std::vector<std::pair<std::string, bool>> classes;
            std::optional<bool> disabled;
        };

        class Listener final : public Rml::EventListener
        {
        public:
            explicit Listener(RmlDomBridgeState *owner)
                : m_Owner(owner)
            {
            }

            void ProcessEvent(Rml::Event &event) override
            {
                if (!m_Owner)
                    return;

                Rml::Element *current = event.GetCurrentElement();
                if (!current)
                    return;

                WidgetDomEventType eventType;
                if (!TryParseRmlEventName(event.GetType(), eventType))
                    return;

                if (current->HasAttribute("disabled") &&
                    (eventType == WidgetDomEventType::Click || eventType == WidgetDomEventType::Pressed || eventType == WidgetDomEventType::Released))
                {
                    return;
                }

                const std::string id = current->GetId();
                if (id.empty())
                    return;

                std::function<void()> cb;
                {
                    std::lock_guard<std::recursive_mutex> lock(GameUISystem::GetRmlMutex());
                    auto it = m_Owner->callbacks.find(DomKey{ id, eventType });
                    if (it != m_Owner->callbacks.end())
                    {
                        cb = it->second;
                    }
                }

                if (!cb)
                    return;

                if (Application::GetInstance() && std::this_thread::get_id() != Application::GetMainThreadId())
                {
                    Application::SubmitToMainThread(std::move(cb), "RmlDomEvent");
                }
                else
                {
                    cb();
                }
            }

        private:
            RmlDomBridgeState *m_Owner = nullptr;
        };

        RmlDomBridgeState()
            : listener(std::make_unique<Listener>(this))
        {
        }

        std::unique_ptr<Listener> listener;
        std::unordered_map<DomKey, std::function<void()>, DomKeyHash> callbacks;
        std::vector<DomKey> attachedListeners;
        std::unordered_map<std::string, PendingElementMutations> pendingMutations;
    };

    WidgetCanvas::WidgetCanvas(Scene *scene)
        : m_ViewportSize({ 1280, 720 })
        , m_RmlBridge(std::make_shared<RmlDomBridgeState>())
    {
        (void)scene;
    }

    WidgetCanvas::~WidgetCanvas()
    {
        DetachRmlDocument(m_AttachedRmlDoc);
        ClearAllRmlEventCallbacks();
    }

    void WidgetCanvas::CollectDependencies(std::vector<AssetHandle> &outDeps) const
    {
        for (const auto &child : m_ChildWidgets)
        {
            if (child.enabled && child.handle != AssetHandle(0))
                outDeps.push_back(child.handle);
        }
    }

    bool WidgetCanvas::Serialize(const std::filesystem::path &filepath)
    {
        Serializer sr(filepath);
        SerializeWidgetCanvasToSerializer(
            name, m_Enabled, m_BlocksWidgetsBelow,
            m_RmlDocumentPath, m_RmlSource, m_RmlStyleSheet,
            m_ScaleMode, m_ReferenceResolution,
            m_MatchWidthOrHeight, m_MinUiScale, m_MaxUiScale,
            m_ChildWidgets, sr);
        const bool ok = sr.SerializeBinary(AssetType::Widget, handle, 1, true);
        if (ok)
            SetDirtyFlag(false);
        return ok;
    }

    std::string WidgetCanvas::SerializeToString() const
    {
        Serializer sr("");
        SerializeWidgetCanvasToSerializer(
            name, m_Enabled, m_BlocksWidgetsBelow,
            m_RmlDocumentPath, m_RmlSource, m_RmlStyleSheet,
            m_ScaleMode, m_ReferenceResolution,
            m_MatchWidthOrHeight, m_MinUiScale, m_MaxUiScale,
            m_ChildWidgets, sr);
        return sr.GetRoot().dump();
    }

    bool WidgetCanvas::DeserializeFromString(const std::string &jsonData)
    {
        if (jsonData.empty())
            return false;

        JsonNode fileNode = Serializer::DeserializeFromString(jsonData);
        JsonNode widgetNode = fileNode["Widget"];
        if (!widgetNode)
            return false;

        DeserializeWidgetCanvasNode(
            widgetNode,
            name,
            m_Enabled,
            m_BlocksWidgetsBelow,
            m_RmlDocumentPath,
            m_RmlSource,
            m_RmlStyleSheet,
            m_ScaleMode,
            m_ReferenceResolution,
            m_MatchWidthOrHeight,
            m_MinUiScale,
            m_MaxUiScale,
            m_ChildWidgets);

        MarkRmlDirty();
        return true;
    }

    Ref<WidgetCanvas> WidgetCanvas::Deserialize(const std::filesystem::path &filepath)
    {
        if (!std::filesystem::exists(filepath))
            return nullptr;

        JsonNode fileNode = Serializer::Deserialize(filepath);
        JsonNode widgetNode = fileNode["Widget"];
        if (!widgetNode)
            return nullptr;

        Ref<WidgetCanvas> widget = CreateRef<WidgetCanvas>(nullptr);
        DeserializeWidgetCanvasNode(
            widgetNode,
            widget->name,
            widget->m_Enabled,
            widget->m_BlocksWidgetsBelow,
            widget->m_RmlDocumentPath,
            widget->m_RmlSource,
            widget->m_RmlStyleSheet,
            widget->m_ScaleMode,
            widget->m_ReferenceResolution,
            widget->m_MatchWidthOrHeight,
            widget->m_MinUiScale,
            widget->m_MaxUiScale,
            widget->m_ChildWidgets);

        widget->MarkRmlDirty();
        widget->SetDirtyFlag(false);
        widget->SetReadyFlag(true);
        return widget;
    }

    // -------------------------------------------------------------------------
    // RmlUi DOM Bridge
    // -------------------------------------------------------------------------
    void WidgetCanvas::AttachRmlDocument(Rml::ElementDocument *doc)
    {
        if (!doc || !m_RmlBridge)
            return;

        std::lock_guard<std::recursive_mutex> lock(GameUISystem::GetRmlMutex());
        if (m_AttachedRmlDoc && m_AttachedRmlDoc != doc)
        {
            DetachRmlDocument(m_AttachedRmlDoc);
        }

        m_AttachedRmlDoc = doc;

        for (const auto &[id, mut] : m_RmlBridge->pendingMutations)
        {
            Rml::Element *el = doc->GetElementById(id);
            if (!el)
                continue;

            if (mut.innerRml.has_value())
                el->SetInnerRML(*mut.innerRml);

            for (const auto &[prop, val] : mut.styles)
                el->SetProperty(prop, val);

            for (const auto &[attr, val] : mut.attributes)
                el->SetAttribute(attr, val);

            for (const auto &[cls, active] : mut.classes)
                el->SetClass(cls, active);

            if (mut.disabled.has_value())
            {
                if (*mut.disabled)
                    el->SetAttribute("disabled", "");
                else
                    el->RemoveAttribute("disabled");
            }
        }
        m_RmlBridge->pendingMutations.clear();

        m_RmlBridge->attachedListeners.clear();
        for (const auto &[key, _] : m_RmlBridge->callbacks)
        {
            if (Rml::Element *el = doc->GetElementById(key.elementId))
            {
                el->AddEventListener(DomEventTypeToRmlEventName(key.eventType), m_RmlBridge->listener.get());
                m_RmlBridge->attachedListeners.push_back(key);
            }
        }
    }

    void WidgetCanvas::DetachRmlDocument(Rml::ElementDocument *doc)
    {
        if (!m_RmlBridge)
            return;

        std::lock_guard<std::recursive_mutex> lock(GameUISystem::GetRmlMutex());
        if (!m_AttachedRmlDoc || (doc && m_AttachedRmlDoc != doc))
            return;

        for (const auto &key : m_RmlBridge->attachedListeners)
        {
            if (Rml::Element *el = m_AttachedRmlDoc->GetElementById(key.elementId))
            {
                el->RemoveEventListener(DomEventTypeToRmlEventName(key.eventType), m_RmlBridge->listener.get());
            }
        }
        m_RmlBridge->attachedListeners.clear();
        m_AttachedRmlDoc = nullptr;
    }

    Rml::Element *WidgetCanvas::FindRmlElementById(const std::string &id) const
    {
        if (!m_AttachedRmlDoc || id.empty())
            return nullptr;
        return m_AttachedRmlDoc->GetElementById(id);
    }

    bool WidgetCanvas::HasRmlElementId(const std::string &id) const
    {
        if (id.empty())
            return false;

        std::lock_guard<std::recursive_mutex> lock(GameUISystem::GetRmlMutex());
        if (m_AttachedRmlDoc)
        {
            return m_AttachedRmlDoc->GetElementById(id) != nullptr;
        }

        if (m_ParsedRmlIdsDirty)
        {
            m_ParsedRmlIds.clear();
            if (!m_RmlSource.empty())
            {
                ParseRmlElementIdsFromMarkup(m_RmlSource, m_ParsedRmlIds);
            }
            else if (!m_RmlDocumentPath.empty())
            {
                const std::filesystem::path resolved = RmlUiFileInterface::ResolvePath(m_RmlDocumentPath);
                std::ifstream file(resolved);
                if (file.is_open())
                {
                    std::stringstream ss;
                    ss << file.rdbuf();
                    ParseRmlElementIdsFromMarkup(ss.str(), m_ParsedRmlIds);
                }
            }
            m_ParsedRmlIdsDirty = false;
        }

        return m_ParsedRmlIds.contains(id);
    }

    void WidgetCanvas::SetRmlEventCallback(const std::string &elementId, WidgetDomEventType eventType, std::function<void()> callback)
    {
        if (!m_RmlBridge || elementId.empty())
            return;

        std::lock_guard<std::recursive_mutex> lock(GameUISystem::GetRmlMutex());
        const RmlDomBridgeState::DomKey key{ elementId, eventType };

        if (!callback)
        {
            ClearRmlEventCallback(elementId, eventType);
            return;
        }

        const bool existed = m_RmlBridge->callbacks.contains(key);
        m_RmlBridge->callbacks[key] = std::move(callback);

        if (!existed && m_AttachedRmlDoc)
        {
            if (Rml::Element *el = m_AttachedRmlDoc->GetElementById(elementId))
            {
                el->AddEventListener(DomEventTypeToRmlEventName(eventType), m_RmlBridge->listener.get());
                m_RmlBridge->attachedListeners.push_back(key);
            }
        }
    }

    void WidgetCanvas::ClearRmlEventCallback(const std::string &elementId, WidgetDomEventType eventType)
    {
        if (!m_RmlBridge || elementId.empty())
            return;

        std::lock_guard<std::recursive_mutex> lock(GameUISystem::GetRmlMutex());
        const RmlDomBridgeState::DomKey key{ elementId, eventType };
        m_RmlBridge->callbacks.erase(key);

        if (m_AttachedRmlDoc)
        {
            if (Rml::Element *el = m_AttachedRmlDoc->GetElementById(elementId))
            {
                el->RemoveEventListener(DomEventTypeToRmlEventName(eventType), m_RmlBridge->listener.get());
            }
        }

        auto &attached = m_RmlBridge->attachedListeners;
        attached.erase(std::remove(attached.begin(), attached.end(), key), attached.end());
    }

    void WidgetCanvas::ClearAllRmlEventCallbacks()
    {
        if (!m_RmlBridge)
            return;

        std::lock_guard<std::recursive_mutex> lock(GameUISystem::GetRmlMutex());
        if (m_AttachedRmlDoc)
        {
            for (const auto &key : m_RmlBridge->attachedListeners)
            {
                if (Rml::Element *el = m_AttachedRmlDoc->GetElementById(key.elementId))
                {
                    el->RemoveEventListener(DomEventTypeToRmlEventName(key.eventType), m_RmlBridge->listener.get());
                }
            }
        }
        m_RmlBridge->attachedListeners.clear();
        m_RmlBridge->callbacks.clear();
    }

    void WidgetCanvas::SetRmlElementText(const std::string &id, const std::string &text)
    {
        SetRmlElementInnerRml(id, EscapeXmlText(text));
    }

    std::string WidgetCanvas::GetRmlElementText(const std::string &id) const
    {
        std::lock_guard<std::recursive_mutex> lock(GameUISystem::GetRmlMutex());
        if (Rml::Element *el = FindRmlElementById(id))
        {
            return UnescapeXmlText(el->GetInnerRML());
        }
        return {};
    }

    void WidgetCanvas::SetRmlElementInnerRml(const std::string &id, const std::string &rml)
    {
        if (id.empty() || !m_RmlBridge)
            return;

        std::lock_guard<std::recursive_mutex> lock(GameUISystem::GetRmlMutex());
        if (Rml::Element *el = FindRmlElementById(id))
        {
            el->SetInnerRML(rml);
        }
        else
        {
            m_RmlBridge->pendingMutations[id].innerRml = rml;
        }
    }

    std::string WidgetCanvas::GetRmlElementInnerRml(const std::string &id) const
    {
        std::lock_guard<std::recursive_mutex> lock(GameUISystem::GetRmlMutex());
        if (Rml::Element *el = FindRmlElementById(id))
        {
            return el->GetInnerRML();
        }
        return {};
    }

    void WidgetCanvas::SetRmlElementVisible(const std::string &id, bool visible)
    {
        SetRmlElementStyle(id, "visibility", visible ? "visible" : "hidden");
    }

    bool WidgetCanvas::GetRmlElementVisible(const std::string &id) const
    {
        std::lock_guard<std::recursive_mutex> lock(GameUISystem::GetRmlMutex());
        if (Rml::Element *el = FindRmlElementById(id))
        {
            const Rml::Property *p = el->GetProperty(Rml::PropertyId::Visibility);
            if (p)
                return p->Get<int>() != static_cast<int>(Rml::Style::Visibility::Hidden);
            return true;
        }
        return false;
    }

    void WidgetCanvas::SetRmlElementColor(const std::string &id, const glm::vec4 &color)
    {
        SetRmlElementStyle(id, "color", FormatRgbaCss(color));
    }

    glm::vec4 WidgetCanvas::GetRmlElementColor(const std::string &id) const
    {
        std::lock_guard<std::recursive_mutex> lock(GameUISystem::GetRmlMutex());
        if (Rml::Element *el = FindRmlElementById(id))
        {
            if (const Rml::Property *p = el->GetProperty(Rml::PropertyId::Color))
                return ColourbToVec4(p->Get<Rml::Colourb>());
        }
        return glm::vec4(1.0f);
    }

    void WidgetCanvas::SetRmlElementBackgroundColor(const std::string &id, const glm::vec4 &color)
    {
        SetRmlElementStyle(id, "background-color", FormatRgbaCss(color));
    }

    glm::vec4 WidgetCanvas::GetRmlElementBackgroundColor(const std::string &id) const
    {
        std::lock_guard<std::recursive_mutex> lock(GameUISystem::GetRmlMutex());
        if (Rml::Element *el = FindRmlElementById(id))
        {
            if (const Rml::Property *p = el->GetProperty(Rml::PropertyId::BackgroundColor))
                return ColourbToVec4(p->Get<Rml::Colourb>());
        }
        return glm::vec4(0.0f);
    }

    void WidgetCanvas::SetRmlElementBorderColor(const std::string &id, const glm::vec4 &color)
    {
        SetRmlElementStyle(id, "border-color", FormatRgbaCss(color));
    }

    glm::vec4 WidgetCanvas::GetRmlElementBorderColor(const std::string &id) const
    {
        std::lock_guard<std::recursive_mutex> lock(GameUISystem::GetRmlMutex());
        if (Rml::Element *el = FindRmlElementById(id))
        {
            if (const Rml::Property *p = el->GetProperty(Rml::PropertyId::BorderTopColor))
                return ColourbToVec4(p->Get<Rml::Colourb>());
        }
        return glm::vec4(0.0f);
    }

    void WidgetCanvas::SetRmlElementOpacity(const std::string &id, float opacity)
    {
        char buf[32];
        std::snprintf(buf, sizeof(buf), "%.4f", opacity);
        SetRmlElementStyle(id, "opacity", buf);
    }

    float WidgetCanvas::GetRmlElementOpacity(const std::string &id) const
    {
        std::lock_guard<std::recursive_mutex> lock(GameUISystem::GetRmlMutex());
        if (Rml::Element *el = FindRmlElementById(id))
        {
            if (const Rml::Property *p = el->GetProperty(Rml::PropertyId::Opacity))
                return p->Get<float>();
        }
        return 1.0f;
    }

    void WidgetCanvas::SetRmlElementFontSize(const std::string &id, float fontSize)
    {
        char buf[32];
        std::snprintf(buf, sizeof(buf), "%.2fdp", fontSize);
        SetRmlElementStyle(id, "font-size", buf);
    }

    float WidgetCanvas::GetRmlElementFontSize(const std::string &id) const
    {
        std::lock_guard<std::recursive_mutex> lock(GameUISystem::GetRmlMutex());
        if (Rml::Element *el = FindRmlElementById(id))
        {
            if (const Rml::Property *p = el->GetProperty(Rml::PropertyId::FontSize))
                return p->Get<float>();
        }
        return 14.0f;
    }

    void WidgetCanvas::SetRmlElementSize(const std::string &id, const glm::vec2 &size)
    {
        char wBuf[32], hBuf[32];
        std::snprintf(wBuf, sizeof(wBuf), "%.2fdp", size.x);
        std::snprintf(hBuf, sizeof(hBuf), "%.2fdp", size.y);
        SetRmlElementStyle(id, "width", wBuf);
        SetRmlElementStyle(id, "height", hBuf);
    }

    glm::vec2 WidgetCanvas::GetRmlElementSize(const std::string &id) const
    {
        std::lock_guard<std::recursive_mutex> lock(GameUISystem::GetRmlMutex());
        if (Rml::Element *el = FindRmlElementById(id))
        {
            return glm::vec2(el->GetOffsetWidth(), el->GetOffsetHeight());
        }
        return glm::vec2(0.0f);
    }

    void WidgetCanvas::SetRmlElementPosition(const std::string &id, const glm::vec2 &pos)
    {
        char xBuf[32], yBuf[32];
        std::snprintf(xBuf, sizeof(xBuf), "%.2fdp", pos.x);
        std::snprintf(yBuf, sizeof(yBuf), "%.2fdp", pos.y);
        SetRmlElementStyle(id, "left", xBuf);
        SetRmlElementStyle(id, "top", yBuf);
    }

    glm::vec2 WidgetCanvas::GetRmlElementPosition(const std::string &id) const
    {
        std::lock_guard<std::recursive_mutex> lock(GameUISystem::GetRmlMutex());
        if (Rml::Element *el = FindRmlElementById(id))
        {
            return glm::vec2(el->GetOffsetLeft(), el->GetOffsetTop());
        }
        return glm::vec2(0.0f);
    }

    void WidgetCanvas::SetRmlElementClass(const std::string &id, const std::string &className, bool active)
    {
        if (id.empty() || className.empty() || !m_RmlBridge)
            return;

        std::lock_guard<std::recursive_mutex> lock(GameUISystem::GetRmlMutex());
        if (Rml::Element *el = FindRmlElementById(id))
        {
            el->SetClass(className, active);
        }
        else
        {
            m_RmlBridge->pendingMutations[id].classes.emplace_back(className, active);
        }
    }

    bool WidgetCanvas::HasRmlElementClass(const std::string &id, const std::string &className) const
    {
        std::lock_guard<std::recursive_mutex> lock(GameUISystem::GetRmlMutex());
        if (Rml::Element *el = FindRmlElementById(id))
        {
            return el->IsClassSet(className);
        }
        return false;
    }

    void WidgetCanvas::SetRmlElementStyle(const std::string &id, const std::string &property, const std::string &value)
    {
        if (id.empty() || property.empty() || !m_RmlBridge)
            return;

        std::lock_guard<std::recursive_mutex> lock(GameUISystem::GetRmlMutex());
        if (Rml::Element *el = FindRmlElementById(id))
        {
            el->SetProperty(property, value);
        }
        else
        {
            m_RmlBridge->pendingMutations[id].styles.emplace_back(property, value);
        }
    }

    void WidgetCanvas::SetRmlElementAttribute(const std::string &id, const std::string &attr, const std::string &value)
    {
        if (id.empty() || attr.empty() || !m_RmlBridge)
            return;

        std::lock_guard<std::recursive_mutex> lock(GameUISystem::GetRmlMutex());
        if (Rml::Element *el = FindRmlElementById(id))
        {
            el->SetAttribute(attr, value);
        }
        else
        {
            m_RmlBridge->pendingMutations[id].attributes.emplace_back(attr, value);
        }
    }

    std::string WidgetCanvas::GetRmlElementAttribute(const std::string &id, const std::string &attr) const
    {
        if (id.empty() || attr.empty())
            return {};

        std::lock_guard<std::recursive_mutex> lock(GameUISystem::GetRmlMutex());
        if (Rml::Element *el = FindRmlElementById(id))
        {
            return el->GetAttribute<Rml::String>(attr, Rml::String());
        }
        return {};
    }

    bool WidgetCanvas::IsRmlElementHovered(const std::string &id) const
    {
        std::lock_guard<std::recursive_mutex> lock(GameUISystem::GetRmlMutex());
        if (Rml::Element *el = FindRmlElementById(id))
        {
            return el->IsPseudoClassSet("hover");
        }
        return false;
    }

    void WidgetCanvas::SetRmlElementDisabled(const std::string &id, bool disabled)
    {
        if (id.empty() || !m_RmlBridge)
            return;

        std::lock_guard<std::recursive_mutex> lock(GameUISystem::GetRmlMutex());
        if (Rml::Element *el = FindRmlElementById(id))
        {
            if (disabled)
                el->SetAttribute("disabled", "");
            else
                el->RemoveAttribute("disabled");
        }
        else
        {
            m_RmlBridge->pendingMutations[id].disabled = disabled;
        }
    }

    bool WidgetCanvas::IsRmlElementDisabled(const std::string &id) const
    {
        std::lock_guard<std::recursive_mutex> lock(GameUISystem::GetRmlMutex());
        if (Rml::Element *el = FindRmlElementById(id))
        {
            return el->HasAttribute("disabled");
        }
        return false;
    }
}
