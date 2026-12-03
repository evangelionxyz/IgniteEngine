// Copyright (c) 2026 Evangelion Manuhutu

#pragma once
#ifndef IGN_WIDGET_CANVAS_HPP
#define IGN_WIDGET_CANVAS_HPP

#include "widget_container.hpp"

#include <functional>
#include <memory>
#include <unordered_set>

namespace Rml
{
    class Element;
    class ElementDocument;
}

namespace ignite
{
    enum class WidgetScaleMode : uint8_t
    {
        ConstantPixelSize = 0,
        ScaleToReferenceResolution = 1,
        ScaleDpWithViewport = 2
    };

    enum class WidgetDomEventType : uint8_t
    {
        Click = 0,
        Pressed = 1,
        Released = 2,
        HoverEnter = 3,
        HoverExit = 4,
        Change = 5,
        Submit = 6
    };

    struct WidgetChildEntry
    {
        AssetHandle handle = AssetHandle(0);
        bool enabled = true;
        bool blockWidgetsBelow = true;
    };

    class IGN_API WidgetCanvas : public Asset
    {
    public:
        WidgetCanvas(Scene *scene = nullptr);
        ~WidgetCanvas();

        WidgetID GetNextItemId();

        virtual bool Serialize(const std::filesystem::path &filepath) override;
        static Ref<WidgetCanvas> Deserialize(const std::filesystem::path &filepath);

        std::string SerializeToString() const;
        bool DeserializeFromString(const std::string &jsonData);

        inline void SetViewportSize(uint32_t width, uint32_t height)
        {
            if (m_ViewportSize.x != width || m_ViewportSize.y != height)
            {
                m_ViewportSize = { width, height };
                if (m_Root) m_Root->MarkLayoutDirty();
            }
        }
        const glm::uvec2 &GetViewportSize() const { return m_ViewportSize; }

        void SetName(const std::string &newName) { name = newName; }
        const std::string &GetName() const { return name; }

        void SetEnabled(bool enabled) { m_Enabled = enabled; }
        bool IsEnabled() const { return m_Enabled; }

        void SetBlocksWidgetsBelow(bool blockWidgetsBelow) { m_BlocksWidgetsBelow = blockWidgetsBelow; }
        bool BlocksWidgetsBelow() const { return m_BlocksWidgetsBelow; }

        void SetRmlDocumentPath(const std::string &path)
        {
            if (m_RmlDocumentPath != path)
            {
                m_RmlDocumentPath = path;
                MarkRmlDirty();
            }
        }
        const std::string &GetRmlDocumentPath() const { return m_RmlDocumentPath; }

        void SetRmlSource(const std::string &source)
        {
            if (m_RmlSource != source)
            {
                m_RmlSource = source;
                MarkRmlDirty();
            }
        }
        const std::string &GetRmlSource() const { return m_RmlSource; }

        void SetRmlStyleSheet(const std::string &rcss)
        {
            if (m_RmlStyleSheet != rcss)
            {
                m_RmlStyleSheet = rcss;
                MarkRmlDirty();
            }
        }
        const std::string &GetRmlStyleSheet() const { return m_RmlStyleSheet; }

        bool HasRmlDocument() const { return !m_RmlDocumentPath.empty() || !m_RmlSource.empty(); }
        void MarkRmlDirty()
        {
            ++m_RmlRevision;
            m_ParsedRmlIdsDirty = true;
        }
        uint64_t GetRmlRevision() const { return m_RmlRevision; }

        // RmlUi live DOM bridge
        void AttachRmlDocument(Rml::ElementDocument *doc);
        void DetachRmlDocument(Rml::ElementDocument *doc);
        Rml::ElementDocument *GetAttachedRmlDocument() const { return m_AttachedRmlDoc; }
        Rml::Element *FindRmlElementById(const std::string &id) const;
        bool HasRmlElementId(const std::string &id) const;

        void SetRmlEventCallback(const std::string &elementId, WidgetDomEventType eventType, std::function<void()> callback);
        void ClearRmlEventCallback(const std::string &elementId, WidgetDomEventType eventType);
        void ClearAllRmlEventCallbacks();

        void SetRmlElementText(const std::string &id, const std::string &text);
        std::string GetRmlElementText(const std::string &id) const;
        void SetRmlElementInnerRml(const std::string &id, const std::string &rml);
        void SetRmlElementVisible(const std::string &id, bool visible);
        bool GetRmlElementVisible(const std::string &id) const;
        void SetRmlElementColor(const std::string &id, const glm::vec4 &color);
        glm::vec4 GetRmlElementColor(const std::string &id) const;
        void SetRmlElementBackgroundColor(const std::string &id, const glm::vec4 &color);
        glm::vec4 GetRmlElementBackgroundColor(const std::string &id) const;
        void SetRmlElementBorderColor(const std::string &id, const glm::vec4 &color);
        glm::vec4 GetRmlElementBorderColor(const std::string &id) const;
        void SetRmlElementOpacity(const std::string &id, float opacity);
        float GetRmlElementOpacity(const std::string &id) const;
        void SetRmlElementFontSize(const std::string &id, float fontSize);
        float GetRmlElementFontSize(const std::string &id) const;
        void SetRmlElementSize(const std::string &id, const glm::vec2 &size);
        glm::vec2 GetRmlElementSize(const std::string &id) const;
        void SetRmlElementPosition(const std::string &id, const glm::vec2 &pos);
        glm::vec2 GetRmlElementPosition(const std::string &id) const;
        void SetRmlElementClass(const std::string &id, const std::string &className, bool active);
        bool HasRmlElementClass(const std::string &id, const std::string &className) const;
        void SetRmlElementStyle(const std::string &id, const std::string &property, const std::string &value);
        void SetRmlElementAttribute(const std::string &id, const std::string &attr, const std::string &value);
        bool IsRmlElementHovered(const std::string &id) const;
        void SetRmlElementDisabled(const std::string &id, bool disabled);
        bool IsRmlElementDisabled(const std::string &id) const;

        void SetScaleMode(WidgetScaleMode mode)
        {
            if (m_ScaleMode != mode)
            {
                m_ScaleMode = mode;
                MarkRmlDirty();
            }
        }
        WidgetScaleMode GetScaleMode() const { return m_ScaleMode; }

        void SetReferenceResolution(const glm::uvec2 &res)
        {
            const glm::uvec2 clamped = { std::max(1u, res.x), std::max(1u, res.y) };
            if (m_ReferenceResolution != clamped)
            {
                m_ReferenceResolution = clamped;
                MarkRmlDirty();
            }
        }
        const glm::uvec2 &GetReferenceResolution() const { return m_ReferenceResolution; }

        WidgetID AddButton(WidgetContainer *container, const std::string &text);
        WidgetID AddLabel(WidgetContainer *container, const std::string &text);
        WidgetID AddContainer(WidgetContainer *container = nullptr);
        WidgetID AddImage(WidgetContainer *container = nullptr);
        WidgetID AddBoxSizing(WidgetContainer *container = nullptr);
        WidgetID AddOverlay(WidgetContainer *container = nullptr);
        bool ReparentItem(WidgetID id, WidgetContainer *newParent);
        bool ReorderItem(WidgetID draggedId, WidgetID targetId, bool insertAfter);
        bool MoveItemUp(WidgetID id);
        bool MoveItemDown(WidgetID id);
        bool RemoveItem(WidgetID id);

        WidgetContainer *CreateRoot(uint32_t width, uint32_t height);
        WidgetContainer *GetRoot() const { return m_Root.get(); }
        void UpdateLayout(uint32_t width, uint32_t height);

        Ref<IWidgetItem> FindItemByName(const std::string &itemName) const;

        static AssetType GetStaticAssetType() { return AssetType::Widget; }
        virtual AssetType GetAssetType() override { return GetStaticAssetType(); }

        std::unordered_map<WidgetID, Ref<IWidgetItem>> &GetItems() { return m_WidgetItems; }
        const std::unordered_map<WidgetID, Ref<IWidgetItem>> &GetItems() const { return m_WidgetItems; }

        std::vector<WidgetChildEntry> &GetChildWidgets() { return m_ChildWidgets; }
        const std::vector<WidgetChildEntry> &GetChildWidgets() const { return m_ChildWidgets; }

    private:
        std::string name;

        // ID, Widget
        std::unordered_map<WidgetID, Ref<IWidgetItem>> m_WidgetItems;
        std::vector<WidgetChildEntry> m_ChildWidgets;

        Ref<WidgetContainer> m_Root = nullptr;
        bool m_Enabled = true;
        bool m_BlocksWidgetsBelow = false;
        WidgetID m_NextWidgetItemId = 0;

        glm::uvec2 m_ViewportSize;

        std::string m_RmlDocumentPath;
        std::string m_RmlSource;
        std::string m_RmlStyleSheet;
        uint64_t m_RmlRevision = 0;

        WidgetScaleMode m_ScaleMode = WidgetScaleMode::ScaleToReferenceResolution;
        glm::uvec2 m_ReferenceResolution = { 1920, 1080 };

        struct RmlDomBridgeState;
        Rml::ElementDocument *m_AttachedRmlDoc = nullptr;
        std::shared_ptr<RmlDomBridgeState> m_RmlBridge;
        mutable std::unordered_set<std::string> m_ParsedRmlIds;
        mutable bool m_ParsedRmlIdsDirty = true;
    };
}

#endif
