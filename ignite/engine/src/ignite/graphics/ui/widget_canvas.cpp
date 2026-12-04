// Copyright (c) 2026 Evangelion Manuhutu

#include "ignite_pch.hpp"

#include "widget_canvas.hpp"
#include "widget_container.hpp"
#include "widget_label.hpp"
#include "widget_button.hpp"
#include "widget_image.hpp"

#include "ignite/core/application.hpp"
#include "ignite/graphics/ui/game_ui_system.hpp"
#include "ignite/graphics/ui/rmlui_nri_backend.hpp"
#include "ignite/serializer/serializer.hpp"
#include "ignite/asset/asset_manager.hpp"
#include "ignite/graphics/renderer.hpp"
#include "ignite/graphics/font.hpp"
#include "ignite/graphics/texture.hpp"

#include <RmlUi/Core/Element.h>
#include <RmlUi/Core/ElementDocument.h>
#include <RmlUi/Core/Event.h>
#include <RmlUi/Core/EventListener.h>
#include <RmlUi/Core/Property.h>
#include <RmlUi/Core/PropertyIdSet.h>

#include <cctype>
#include <cstdio>
#include <fstream>
#include <sstream>
#include <thread>

namespace ignite
{
    namespace
    {
        void CollectDfsItems(
            const Ref<IWidgetItem> &item,
            std::unordered_set<WidgetID> &visited,
            std::vector<Ref<IWidgetItem>> &outItems)
        {
            if (!item || visited.contains(item->id))
            {
                return;
            }

            visited.insert(item->id);
            outItems.push_back(item);
            for (const Ref<IWidgetItem> &child : item->children)
            {
                CollectDfsItems(child, visited, outItems);
            }
        }

        void SerializeWidgetCanvasToSerializer(
            const std::string &canvasName,
            bool enabled,
            bool blocksWidgetsBelow,
            const std::string &rmlDocumentPath,
            const std::string &rmlSource,
            const std::string &rmlStyleSheet,
            WidgetScaleMode scaleMode,
            const glm::uvec2 &referenceResolution,
            const WidgetContainer *root,
            const std::unordered_map<WidgetID, Ref<IWidgetItem>> &widgetItems,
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
            if (!rmlDocumentPath.empty())
                sr.AddKeyValue("RmlDocumentPath", rmlDocumentPath);
            if (!rmlSource.empty())
                sr.AddKeyValue("RmlSource", rmlSource);
            if (!rmlStyleSheet.empty())
                sr.AddKeyValue("RmlStyleSheet", rmlStyleSheet);

            std::vector<Ref<IWidgetItem>> orderedItems;
            orderedItems.reserve(widgetItems.size());
            std::unordered_set<WidgetID> visited;

            if (root)
            {
                auto rootIt = widgetItems.find(root->id);
                if (rootIt != widgetItems.end() && rootIt->second)
                {
                    CollectDfsItems(rootIt->second, visited, orderedItems);
                }
            }

            std::vector<WidgetID> orphanIds;
            for (const auto &[id, item] : widgetItems)
            {
                if (item && !visited.contains(id))
                {
                    orphanIds.push_back(id);
                }
            }
            std::sort(orphanIds.begin(), orphanIds.end());
            for (WidgetID id : orphanIds)
            {
                CollectDfsItems(widgetItems.at(id), visited, orderedItems);
            }

            sr.BeginSequence("Items");
            for (const Ref<IWidgetItem> &item : orderedItems)
            {
                if (!item)
                {
                    continue;
                }

                sr.BeginMap();
                sr.AddKeyValue("Name", item->name);
                sr.AddKeyValue("ID", item->id);
                const WidgetID parentId = item->parent
                    ? item->parent->id
                    : (item.get() == root ? item->id : -1);
                sr.AddKeyValue("ParentID", parentId);
                sr.AddKeyValue("Type", static_cast<int>(item->GetWidgetType()));
                sr.AddKeyValue("ZIndex", item->zIndex);

                // Layout properties
                sr.AddKeyValue("Position", item->layout.position);
                sr.AddKeyValue("WidthMode", static_cast<int>(item->layout.widthMode));
                sr.AddKeyValue("HeightMode", static_cast<int>(item->layout.heightMode));
                sr.AddKeyValue("Width", item->layout.width);
                sr.AddKeyValue("Height", item->layout.height);
                sr.AddKeyValue("MinWidth", item->layout.minWidth);
                sr.AddKeyValue("MinHeight", item->layout.minHeight);
                sr.AddKeyValue("MaxWidth", item->layout.maxWidth);
                sr.AddKeyValue("MaxHeight", item->layout.maxHeight);
                sr.AddKeyValue("Margin", item->layout.margin);
                sr.AddKeyValue("Padding", item->layout.padding);
                sr.AddKeyValue("VerticalAlignment", static_cast<int>(item->layout.verticalAlignment));
                sr.AddKeyValue("HorizontalAlignment", static_cast<int>(item->layout.horizontalAlignment));
                sr.AddKeyValue("PositionType", static_cast<int>(item->layout.positionType));
                sr.AddKeyValue("Overflow", static_cast<int>(item->layout.overflow));
                sr.AddKeyValue("Visibility", static_cast<int>(item->layout.visibility));

                // Flex properties
                sr.AddKeyValue("FlexDirection", static_cast<int>(item->layout.flex.direction));
                sr.AddKeyValue("JustifyContent", static_cast<int>(item->layout.flex.justifyContent));
                sr.AddKeyValue("AlignItems", static_cast<int>(item->layout.flex.alignItems));
                sr.AddKeyValue("AlignSelf", static_cast<int>(item->layout.flex.alignSelf));
                sr.AddKeyValue("FlexWrap", static_cast<int>(item->layout.flex.wrap));
                sr.AddKeyValue("FlexGrow", item->layout.flex.grow);
                sr.AddKeyValue("FlexShrink", item->layout.flex.shrink);
                sr.AddKeyValue("FlexBasis", item->layout.flex.basis);
                sr.AddKeyValue("FlexGap", item->layout.flex.gap);

                // UIStyle properties
                sr.AddKeyValue("Interactable", item->interactable);
                sr.AddKeyValue("BackgroundColor", item->baseStyle.backgroundColor);
                sr.AddKeyValue("BorderColor", item->baseStyle.borderColor);
                sr.AddKeyValue("BorderWidth", item->baseStyle.borderWidth);
                sr.AddKeyValue("CornerRadius", item->baseStyle.cornerRadius);
                sr.AddKeyValue("Opacity", item->baseStyle.opacity);
                sr.AddKeyValue("ShadowEnabled", item->baseStyle.shadowEnabled);
                sr.AddKeyValue("ShadowColor", item->baseStyle.shadowColor);
                sr.AddKeyValue("ShadowOffset", item->baseStyle.shadowOffset);
                sr.AddKeyValue("ShadowSize", item->baseStyle.shadowSize);
                sr.AddKeyValue("ShadowSoftness", item->baseStyle.shadowSoftness);

                if (item->GetWidgetType() == WidgetType::BoxSizing)
                {
                    if (const Ref<WidgetBoxSizing> boxSizing = item->As<WidgetBoxSizing>())
                    {
                        sr.AddKeyValue("BoxMinSize", boxSizing->minSize);
                        sr.AddKeyValue("BoxMaxSize", boxSizing->maxSize);
                    }
                }

                if (item->GetWidgetType() == WidgetType::Button)
                {
                    if (const Ref<WidgetButton> button = item->As<WidgetButton>())
                    {
                        sr.AddKeyValue("ImageHandle", static_cast<uint64_t>(button->imageHandle));
                        sr.AddKeyValue("NormalColor", button->style.color);
                        sr.AddKeyValue("HoverColor", button->style.hoverColor);
                        sr.AddKeyValue("PressedColor", button->style.pressedColor);
                        sr.AddKeyValue("DisabledColor", button->style.disabledColor);
                        sr.AddKeyValue("BorderColor", button->style.borderColor);
                        sr.AddKeyValue("BorderWidth", button->style.borderWidth);
                        sr.AddKeyValue("CornerRadius", button->style.cornerRadius);

                        if (button->label)
                        {
                            sr.AddKeyValue("FontHandle", static_cast<uint64_t>(button->label->fontHandle));
                            sr.AddKeyValue("Text", button->label->text);
                            sr.AddKeyValue("TextColor", button->label->style.color);
                            sr.AddKeyValue("FontSize", button->label->style.fontSize);
                            sr.AddKeyValue("Kerning", button->label->style.kerning);
                            sr.AddKeyValue("LineSpacing", button->label->style.lineSpacing);
                            sr.AddKeyValue("TextShadowEnabled", button->label->style.shadowEnabled);
                            sr.AddKeyValue("TextShadowColor", button->label->style.shadowColor);
                            sr.AddKeyValue("TextShadowOffset", button->label->style.shadowOffset);
                        }
                    }
                }

                if (item->GetWidgetType() == WidgetType::Label)
                {
                    if (const Ref<WidgetLabel> label = item->As<WidgetLabel>())
                    {
                        sr.AddKeyValue("Text", label->text);
                        sr.AddKeyValue("Color", label->style.color);
                        sr.AddKeyValue("FontHandle", static_cast<uint64_t>(label->fontHandle));
                        sr.AddKeyValue("FontSize", label->style.fontSize);
                        sr.AddKeyValue("Kerning", label->style.kerning);
                        sr.AddKeyValue("LineSpacing", label->style.lineSpacing);
                        sr.AddKeyValue("TextShadowEnabled", label->style.shadowEnabled);
                        sr.AddKeyValue("TextShadowColor", label->style.shadowColor);
                        sr.AddKeyValue("TextShadowOffset", label->style.shadowOffset);
                    }
                }

                if (item->GetWidgetType() == WidgetType::Image)
                {
                    if (const Ref<WidgetImage> img = item->As<WidgetImage>())
                    {
                        sr.AddKeyValue("ImageHandle", static_cast<uint64_t>(img->imageHandle));
                        sr.AddKeyValue("TintColor", img->tintColor);
                        sr.AddKeyValue("UV0", img->uv0);
                        sr.AddKeyValue("UV1", img->uv1);
                    }
                }

                sr.EndMap();
            }
            sr.EndSequence();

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
            std::unordered_map<WidgetID, Ref<IWidgetItem>> &outWidgetItems,
            std::vector<WidgetChildEntry> &outChildWidgets,
            Ref<WidgetContainer> &outRoot,
            WidgetID &outNextWidgetItemId,
            glm::uvec2 &outViewportSize,
            bool applyLegacyShadowDefaults)
        {
            outRoot.reset();
            outWidgetItems.clear();
            outChildWidgets.clear();
            outNextWidgetItemId = 0;
            outRmlDocumentPath.clear();
            outRmlSource.clear();
            outRmlStyleSheet.clear();
            outScaleMode = WidgetScaleMode::ScaleToReferenceResolution;
            outReferenceResolution = { 1920, 1080 };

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
            if (widgetNode["RmlDocumentPath"]) outRmlDocumentPath = widgetNode["RmlDocumentPath"].as<std::string>();
            if (widgetNode["RmlSource"]) outRmlSource = widgetNode["RmlSource"].as<std::string>();
            if (widgetNode["RmlStyleSheet"]) outRmlStyleSheet = widgetNode["RmlStyleSheet"].as<std::string>();

            std::vector<WidgetID> loadedOrder;
            std::unordered_map<int, int> parentMap;
            if (JsonNode itemsNode = widgetNode["Items"]; itemsNode && itemsNode.IsSequence())
            {
                for (const JsonNode &itemNode : itemsNode)
                {
                    if (!itemNode["ID"] || !itemNode["Type"])
                        continue;

                    const WidgetType type = static_cast<WidgetType>(itemNode["Type"].as<int>());
                    const WidgetID id = itemNode["ID"].as<int>();
                    const WidgetID parentID = itemNode["ParentID"].as<int>();

                    Ref<IWidgetItem> item = nullptr;
                    switch (type)
                    {
                        case WidgetType::Container: item = CreateRef<WidgetContainer>(id); break;
                        case WidgetType::Button:    item = CreateRef<WidgetButton>("", id); break;
                        case WidgetType::Label:     item = CreateRef<WidgetLabel>("", id); break;
                        case WidgetType::Image:     item = CreateRef<WidgetImage>(id); break;
                        case WidgetType::BoxSizing: item = CreateRef<WidgetBoxSizing>(id); break;
                        case WidgetType::Overlay:   item = CreateRef<WidgetOverlay>(id); break;
                        default: break;
                    }

                    if (!item)
                        continue;

                    if (auto n = itemNode["Name"]) item->name = n.as<std::string>();
                    if (auto n = itemNode["ID"]) item->id = n.as<int>();
                    if (auto n = itemNode["ZIndex"]) item->zIndex = n.as<int>();

                    if (auto n = itemNode["Position"]) item->layout.position = n.as<glm::vec2>();
                    if (auto n = itemNode["WidthMode"]) item->layout.widthMode = static_cast<SizeMode>(n.as<int>());
                    if (auto n = itemNode["HeightMode"]) item->layout.heightMode = static_cast<SizeMode>(n.as<int>());

                    if (auto n = itemNode["Width"]) item->layout.width = n.as<float>();
                    else if (auto n = itemNode["Size"]) item->layout.width = n.as<glm::vec2>().x;

                    if (auto n = itemNode["Height"]) item->layout.height = n.as<float>();
                    else if (auto n = itemNode["Size"]) item->layout.height = n.as<glm::vec2>().y;

                    if (auto n = itemNode["MinWidth"]) item->layout.minWidth = n.as<float>();
                    if (auto n = itemNode["MinHeight"]) item->layout.minHeight = n.as<float>();
                    if (auto n = itemNode["MaxWidth"]) item->layout.maxWidth = n.as<float>();
                    if (auto n = itemNode["MaxHeight"]) item->layout.maxHeight = n.as<float>();

                    if (auto n = itemNode["Margin"])
                    {
                        try { item->layout.margin = n.as<glm::vec4>(); }
                        catch (...) { item->layout.margin = glm::vec4(n.as<float>()); }
                    }

                    if (auto n = itemNode["Padding"])
                    {
                        try { item->layout.padding = n.as<glm::vec4>(); }
                        catch (...) { item->layout.padding = glm::vec4(n.as<float>()); }
                    }

                    if (auto n = itemNode["VerticalAlignment"]) item->layout.verticalAlignment = static_cast<VerticalAlignment>(n.as<int>());
                    if (auto n = itemNode["HorizontalAlignment"]) item->layout.horizontalAlignment = static_cast<HorizontalAlignment>(n.as<int>());
                    if (auto n = itemNode["PositionType"]) item->layout.positionType = static_cast<PositionType>(n.as<int>());
                    if (auto n = itemNode["Overflow"]) item->layout.overflow = static_cast<OverflowMode>(n.as<int>());

                    if (auto n = itemNode["Visibility"])
                        item->layout.visibility = static_cast<VisibilityMode>(n.as<int>());
                    else if (auto n = itemNode["Visible"])
                        item->layout.visibility = n.as<bool>() ? VisibilityMode::Visible : VisibilityMode::Hidden;

                    if (auto n = itemNode["FlexDirection"])
                        item->layout.flex.direction = static_cast<FlexDirection>(n.as<int>());
                    else if (auto n = itemNode["Layout"])
                        item->layout.flex.direction = (n.as<int>() == 0) ? FlexDirection::Row : FlexDirection::Column;

                    if (auto n = itemNode["JustifyContent"]) item->layout.flex.justifyContent = static_cast<JustifyContent>(n.as<int>());
                    if (auto n = itemNode["AlignItems"]) item->layout.flex.alignItems = static_cast<AlignItems>(n.as<int>());
                    if (auto n = itemNode["AlignSelf"]) item->layout.flex.alignSelf = static_cast<AlignSelf>(n.as<int>());
                    if (auto n = itemNode["FlexWrap"]) item->layout.flex.wrap = static_cast<FlexWrap>(n.as<int>());
                    if (auto n = itemNode["FlexGrow"]) item->layout.flex.grow = n.as<float>();
                    if (auto n = itemNode["FlexShrink"]) item->layout.flex.shrink = n.as<float>();
                    if (auto n = itemNode["FlexBasis"]) item->layout.flex.basis = n.as<float>();

                    if (auto n = itemNode["FlexGap"]) item->layout.flex.gap = n.as<float>();
                    else if (auto n = itemNode["Gap"]) item->layout.flex.gap = n.as<float>();

                    if (auto n = itemNode["Interactable"]) item->interactable = n.as<bool>();
                    if (auto n = itemNode["BackgroundColor"]) item->baseStyle.backgroundColor = n.as<glm::vec4>();
                    if (auto n = itemNode["BorderColor"]) item->baseStyle.borderColor = n.as<glm::vec4>();
                    if (auto n = itemNode["BorderWidth"]) item->baseStyle.borderWidth = n.as<float>();
                    if (auto n = itemNode["CornerRadius"]) item->baseStyle.cornerRadius = n.as<float>();
                    if (auto n = itemNode["Opacity"]) item->baseStyle.opacity = n.as<float>();

                    if (auto n = itemNode["ShadowEnabled"])
                    {
                        item->baseStyle.shadowEnabled = n.as<bool>();
                    }
                    else if (applyLegacyShadowDefaults)
                    {
                        if (type == WidgetType::Button)
                        {
                            item->baseStyle.shadowEnabled = true;
                            item->baseStyle.shadowColor = glm::vec4(0.0f, 0.015f, 0.04f, 0.58f);
                            item->baseStyle.shadowOffset = glm::vec2(1.0f, 5.0f);
                            item->baseStyle.shadowSize = 6.0f;
                            item->baseStyle.shadowSoftness = 0.34f;
                        }
                        else if (type == WidgetType::Container || type == WidgetType::BoxSizing || type == WidgetType::Overlay)
                        {
                            const bool isCard = (item->baseStyle.backgroundColor.a >= 0.25f)
                                && (item->baseStyle.borderWidth > 0.0f || item->baseStyle.cornerRadius > 2.0f)
                                && (item->layout.width >= 48.0f && item->layout.height >= 24.0f)
                                && (item->layout.width < 1850.0f || item->layout.height < 1020.0f);
                            if (isCard)
                            {
                                item->baseStyle.shadowEnabled = true;
                                item->baseStyle.shadowColor = glm::vec4(0.0f, 0.01f, 0.03f, 0.62f);
                                item->baseStyle.shadowOffset = glm::vec2(1.5f, 7.0f);
                                item->baseStyle.shadowSize = 7.5f;
                                item->baseStyle.shadowSoftness = 0.28f;
                            }
                        }
                    }
                    if (auto n = itemNode["ShadowColor"]) item->baseStyle.shadowColor = n.as<glm::vec4>();
                    if (auto n = itemNode["ShadowOffset"]) item->baseStyle.shadowOffset = n.as<glm::vec2>();
                    if (auto n = itemNode["ShadowSize"]) item->baseStyle.shadowSize = n.as<float>();
                    if (auto n = itemNode["ShadowSoftness"]) item->baseStyle.shadowSoftness = n.as<float>();

                    if (type == WidgetType::BoxSizing)
                    {
                        if (Ref<WidgetBoxSizing> boxSizing = item->As<WidgetBoxSizing>())
                        {
                            if (auto n = itemNode["BoxMinSize"]) boxSizing->minSize = n.as<glm::vec2>();
                            if (auto n = itemNode["BoxMaxSize"]) boxSizing->maxSize = n.as<glm::vec2>();
                        }
                    }
                    else if (type == WidgetType::Container)
                    {
                        if (Ref<WidgetContainer> container = item->As<WidgetContainer>())
                        {
                            if (itemNode["Layout"])
                            {
                                const int oldLayout = itemNode["Layout"].as<int>();
                                container->layout.flex.direction = (oldLayout == 0) ? FlexDirection::Row : FlexDirection::Column;
                            }
                            if (itemNode["Padding"])
                            {
                                try { container->layout.padding = itemNode["Padding"].as<glm::vec4>(); }
                                catch (...) { container->layout.padding = glm::vec4(itemNode["Padding"].as<float>()); }
                            }
                            if (itemNode["Gap"]) container->layout.flex.gap = itemNode["Gap"].as<float>();
                        }
                    }
                    else if (type == WidgetType::Button)
                    {
                        if (Ref<WidgetButton> button = item->As<WidgetButton>())
                        {
                            if (auto n = itemNode["ImageHandle"]) button->imageHandle = AssetHandle(n.as<uint64_t>());
                            if (auto n = itemNode["NormalColor"]) button->style.color = n.as<glm::vec4>();
                            if (auto n = itemNode["HoverColor"]) button->style.hoverColor = n.as<glm::vec4>();
                            if (auto n = itemNode["PressedColor"]) button->style.pressedColor = n.as<glm::vec4>();
                            if (auto n = itemNode["DisabledColor"]) button->style.disabledColor = n.as<glm::vec4>();
                            if (auto n = itemNode["Interactable"]) button->interactable = n.as<bool>();
                            if (auto n = itemNode["BorderColor"]) button->style.borderColor = n.as<glm::vec4>();
                            if (auto n = itemNode["BorderWidth"]) button->style.borderWidth = n.as<float>();
                            if (auto n = itemNode["CornerRadius"]) button->style.cornerRadius = n.as<float>();

                            if (button->label)
                            {
                                if (auto n = itemNode["FontHandle"]) button->label->fontHandle = AssetHandle(n.as<uint64_t>());
                                if (auto n = itemNode["Text"]) button->label->text = n.as<std::string>();
                                if (auto n = itemNode["TextColor"]) button->label->style.color = n.as<glm::vec4>();
                                else if (auto n = itemNode["Color"]) button->label->style.color = n.as<glm::vec4>();
                                if (auto n = itemNode["FontSize"]) button->label->style.fontSize = n.as<float>();
                                if (auto n = itemNode["Kerning"]) button->label->style.kerning = n.as<float>();
                                if (auto n = itemNode["LineSpacing"]) button->label->style.lineSpacing = n.as<float>();
                                if (auto n = itemNode["TextShadowEnabled"]) button->label->style.shadowEnabled = n.as<bool>();
                                if (auto n = itemNode["TextShadowColor"]) button->label->style.shadowColor = n.as<glm::vec4>();
                                if (auto n = itemNode["TextShadowOffset"]) button->label->style.shadowOffset = n.as<glm::vec2>();
                            }
                        }
                    }
                    else if (type == WidgetType::Label)
                    {
                        if (Ref<WidgetLabel> text = item->As<WidgetLabel>())
                        {
                            if (itemNode["FontHandle"]) text->fontHandle = AssetHandle(itemNode["FontHandle"].as<uint64_t>());
                            if (itemNode["Text"]) text->text = itemNode["Text"].as<std::string>();
                            if (itemNode["Color"]) text->style.color = itemNode["Color"].as<glm::vec4>();
                            else if (itemNode["TextColor"]) text->style.color = itemNode["TextColor"].as<glm::vec4>();
                            if (itemNode["FontSize"]) text->style.fontSize = itemNode["FontSize"].as<float>();
                            if (itemNode["Kerning"]) text->style.kerning = itemNode["Kerning"].as<float>();
                            if (itemNode["LineSpacing"]) text->style.lineSpacing = itemNode["LineSpacing"].as<float>();
                            if (auto n = itemNode["TextShadowEnabled"]) text->style.shadowEnabled = n.as<bool>();
                            if (auto n = itemNode["TextShadowColor"]) text->style.shadowColor = n.as<glm::vec4>();
                            if (auto n = itemNode["TextShadowOffset"]) text->style.shadowOffset = n.as<glm::vec2>();
                        }
                    }
                    else if (type == WidgetType::Image)
                    {
                        if (Ref<WidgetImage> img = item->As<WidgetImage>())
                        {
                            if (auto n = itemNode["ImageHandle"]) img->imageHandle = AssetHandle(n.as<uint64_t>());
                            if (auto n = itemNode["TintColor"]) img->tintColor = n.as<glm::vec4>();
                            if (auto n = itemNode["UV0"]) img->uv0 = n.as<glm::vec2>();
                            if (auto n = itemNode["UV1"]) img->uv1 = n.as<glm::vec2>();
                        }
                    }

                    outWidgetItems[id] = item;
                    loadedOrder.push_back(id);
                    parentMap[id] = parentID;
                    outNextWidgetItemId = std::max(outNextWidgetItemId, id + 1);
                }
            }

            for (const WidgetID id : loadedOrder)
            {
                const Ref<IWidgetItem> &item = outWidgetItems[id];
                if (!item)
                {
                    continue;
                }

                const auto parentIt = parentMap.find(id);
                const int parentID = (parentIt != parentMap.end()) ? parentIt->second : -1;

                if (id == parentID || parentID < 0)
                {
                    if (item->GetWidgetType() == WidgetType::Container && !outRoot)
                    {
                        outRoot = item->As<WidgetContainer>();
                        const glm::vec2 rootSize = outRoot->GetSize();
                        if (rootSize.x > 0.0f && rootSize.y > 0.0f)
                        {
                            outViewportSize =
                            {
                                static_cast<uint32_t>(std::max(rootSize.x, 1.0f)),
                                static_cast<uint32_t>(std::max(rootSize.y, 1.0f))
                            };
                        }
                    }
                    continue;
                }

                const auto ownerIt = outWidgetItems.find(parentID);
                if (ownerIt == outWidgetItems.end() || !ownerIt->second)
                {
                    continue;
                }

                item->parent = ownerIt->second.get();
                ownerIt->second->children.push_back(item);
            }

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
    }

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

    WidgetID WidgetCanvas::GetNextItemId()
    {
        while (m_WidgetItems.contains(m_NextWidgetItemId))
        {
            ++m_NextWidgetItemId;
        }
        return m_NextWidgetItemId++;
    }

    bool WidgetCanvas::Serialize(const std::filesystem::path &filepath)
    {
        Serializer sr(filepath);
        SerializeWidgetCanvasToSerializer(name, m_Enabled, m_BlocksWidgetsBelow, m_RmlDocumentPath, m_RmlSource, m_RmlStyleSheet, m_ScaleMode, m_ReferenceResolution, m_Root.get(), m_WidgetItems, m_ChildWidgets, sr);
        sr.Serialize();
        SetDirtyFlag(false);
        return true;
    }

    std::string WidgetCanvas::SerializeToString() const
    {
        Serializer sr("");
        SerializeWidgetCanvasToSerializer(name, m_Enabled, m_BlocksWidgetsBelow, m_RmlDocumentPath, m_RmlSource, m_RmlStyleSheet, m_ScaleMode, m_ReferenceResolution, m_Root.get(), m_WidgetItems, m_ChildWidgets, sr);
        return sr.GetRoot().dump();
    }

    bool WidgetCanvas::DeserializeFromString(const std::string &jsonData)
    {
        if (jsonData.empty())
        {
            return false;
        }

        JsonNode fileNode = Serializer::DeserializeFromString(jsonData);
        JsonNode widgetNode = fileNode["Widget"];
        if (!widgetNode)
        {
            return false;
        }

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
            m_WidgetItems,
            m_ChildWidgets,
            m_Root,
            m_NextWidgetItemId,
            m_ViewportSize,
            false);

        MarkRmlDirty();
        if (m_Root)
        {
            m_Root->MarkLayoutDirty();
            m_Root->MarkPaintDirty();
        }
        return true;
    }

    Ref<WidgetCanvas> WidgetCanvas::Deserialize(const std::filesystem::path &filepath)
    {
        if (!std::filesystem::exists(filepath))
        {
            return nullptr;
        }

        JsonNode fileNode = Serializer::Deserialize(filepath);
        JsonNode widgetNode = fileNode["Widget"];
        if (!widgetNode)
        {
            return nullptr;
        }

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
            widget->m_WidgetItems,
            widget->m_ChildWidgets,
            widget->m_Root,
            widget->m_NextWidgetItemId,
            widget->m_ViewportSize,
            true);

        widget->MarkRmlDirty();
        widget->SetDirtyFlag(false);
        widget->SetReadyFlag(true);
        return widget;
    }

    WidgetID WidgetCanvas::AddButton(WidgetContainer *container, const std::string &text)
    {
        const WidgetID wID = GetNextItemId();
        Ref<WidgetButton> button = CreateRef<WidgetButton>(text, wID);

        if (container)
        {
            button->parent = container;
            container->children.push_back(button);
        }

        m_WidgetItems[wID] = button;
        button->MarkLayoutDirty();
        button->MarkPaintDirty();
        SetDirtyFlag(true);
        return wID;
    }

    WidgetID WidgetCanvas::AddLabel(WidgetContainer *container, const std::string &text)
    {
        const WidgetID wID = GetNextItemId();
        Ref<WidgetLabel> label = CreateRef<WidgetLabel>(text, wID);

        if (container)
        {
            label->parent = container;
            container->children.push_back(label);
        }

        m_WidgetItems[wID] = label;
        label->MarkLayoutDirty();
        label->MarkPaintDirty();
        SetDirtyFlag(true);
        return wID;
    }

    WidgetID WidgetCanvas::AddContainer(WidgetContainer *container)
    {
        const WidgetID wID = GetNextItemId();
        Ref<WidgetContainer> child = CreateRef<WidgetContainer>(wID);

        if (container)
        {
            child->parent = container;
            container->children.push_back(child);
        }

        m_WidgetItems[wID] = child;
        child->MarkLayoutDirty();
        child->MarkPaintDirty();
        SetDirtyFlag(true);
        return wID;
    }

    WidgetID WidgetCanvas::AddImage(WidgetContainer *container)
    {
        const WidgetID wID = GetNextItemId();
        Ref<WidgetImage> image = CreateRef<WidgetImage>(wID);

        if (container)
        {
            image->parent = container;
            container->children.push_back(image);
        }

        m_WidgetItems[wID] = image;
        image->MarkLayoutDirty();
        image->MarkPaintDirty();
        SetDirtyFlag(true);
        return wID;
    }

    WidgetID WidgetCanvas::AddBoxSizing(WidgetContainer *container)
    {
        const WidgetID wID = GetNextItemId();
        Ref<WidgetBoxSizing> box = CreateRef<WidgetBoxSizing>(wID);

        if (container)
        {
            box->parent = container;
            container->children.push_back(box);
        }

        m_WidgetItems[wID] = box;
        box->MarkLayoutDirty();
        box->MarkPaintDirty();
        SetDirtyFlag(true);
        return wID;
    }

    WidgetID WidgetCanvas::AddOverlay(WidgetContainer *container)
    {
        const WidgetID wID = GetNextItemId();
        Ref<WidgetOverlay> overlay = CreateRef<WidgetOverlay>(wID);

        if (container)
        {
            overlay->parent = container;
            container->children.push_back(overlay);
        }

        m_WidgetItems[wID] = overlay;
        overlay->MarkLayoutDirty();
        overlay->MarkPaintDirty();
        SetDirtyFlag(true);
        return wID;
    }

    bool WidgetCanvas::ReparentItem(WidgetID id, WidgetContainer *newParent)
    {
        if (!newParent)
            return false;

        const auto it = m_WidgetItems.find(id);
        if (it == m_WidgetItems.end() || !it->second)
            return false;

        Ref<IWidgetItem> item = it->second;

        // Prevent reparenting root or to itself
        if (m_Root && item.get() == m_Root.get())
            return false;
        if (item.get() == newParent)
            return false;

        // Prevent reparenting to a descendant (cycle check)
        IWidgetItem *check = newParent;
        while (check)
        {
            if (check == item.get())
                return false;
            check = check->parent;
        }

        // Remove from old parent
        if (item->parent)
        {
            auto &siblings = item->parent->children;
            siblings.erase(std::remove_if(siblings.begin(), siblings.end(),
                [&](const Ref<IWidgetItem> &c) { return c.get() == item.get(); }),
                siblings.end());
        }

        // Attach to new parent
        item->parent = newParent;
        newParent->children.push_back(item);
        if (m_Root)
        {
            m_Root->MarkLayoutDirty();
            m_Root->MarkPaintDirty();
        }
        SetDirtyFlag(true);
        return true;
    }

    bool WidgetCanvas::ReorderItem(WidgetID draggedId, WidgetID targetId, bool insertAfter)
    {
        if (draggedId == targetId)
            return false;

        const auto draggedIt = m_WidgetItems.find(draggedId);
        const auto targetIt = m_WidgetItems.find(targetId);
        if (draggedIt == m_WidgetItems.end() || targetIt == m_WidgetItems.end())
            return false;

        Ref<IWidgetItem> dragged = draggedIt->second;
        Ref<IWidgetItem> target = targetIt->second;
        if (!dragged || !target || !target->parent)
            return false;

        // Cannot reorder root
        if (m_Root && dragged.get() == m_Root.get())
            return false;

        // Prevent moving an item inside its own descendant
        IWidgetItem *check = target->parent;
        while (check)
        {
            if (check == dragged.get())
                return false;
            check = check->parent;
        }

        // Remove dragged from current parent
        if (dragged->parent)
        {
            auto &oldSiblings = dragged->parent->children;
            oldSiblings.erase(std::remove_if(oldSiblings.begin(), oldSiblings.end(),
                [&](const Ref<IWidgetItem> &c) { return c.get() == dragged.get(); }),
                oldSiblings.end());
        }

        // Assign new parent
        IWidgetItem *newParent = target->parent;
        dragged->parent = newParent;

        // Insert into newParent->children relative to target
        auto &newSiblings = newParent->children;
        auto insertIt = std::find_if(newSiblings.begin(), newSiblings.end(),
            [&](const Ref<IWidgetItem> &c) { return c.get() == target.get(); });

        if (insertIt != newSiblings.end())
        {
            if (insertAfter)
                ++insertIt;
            newSiblings.insert(insertIt, dragged);
        }
        else
        {
            newSiblings.push_back(dragged);
        }

        if (m_Root)
        {
            m_Root->MarkLayoutDirty();
            m_Root->MarkPaintDirty();
        }
        SetDirtyFlag(true);
        return true;
    }

    bool WidgetCanvas::MoveItemUp(WidgetID id)
    {
        const auto it = m_WidgetItems.find(id);
        if (it == m_WidgetItems.end() || !it->second || !it->second->parent)
            return false;

        Ref<IWidgetItem> item = it->second;
        auto &siblings = item->parent->children;

        for (size_t i = 1; i < siblings.size(); ++i)
        {
            if (siblings[i].get() == item.get())
            {
                std::swap(siblings[i], siblings[i - 1]);
                if (m_Root)
                {
                    m_Root->MarkLayoutDirty();
                    m_Root->MarkPaintDirty();
                }
                SetDirtyFlag(true);
                return true;
            }
        }

        return false;
    }

    bool WidgetCanvas::MoveItemDown(WidgetID id)
    {
        const auto it = m_WidgetItems.find(id);
        if (it == m_WidgetItems.end() || !it->second || !it->second->parent)
            return false;

        Ref<IWidgetItem> item = it->second;
        auto &siblings = item->parent->children;

        for (size_t i = 0; i + 1 < siblings.size(); ++i)
        {
            if (siblings[i].get() == item.get())
            {
                std::swap(siblings[i], siblings[i + 1]);
                if (m_Root)
                {
                    m_Root->MarkLayoutDirty();
                    m_Root->MarkPaintDirty();
                }
                SetDirtyFlag(true);
                return true;
            }
        }

        return false;
    }

    namespace
    {
        static void ResolveCanvasAssetsRecursive(const Ref<IWidgetItem> &item, AssetManager *assetManager)
        {
            if (!item)
                return;

            if (Ref<WidgetButton> button = item->As<WidgetButton>())
            {
                if (assetManager)
                {
                    Ref<Texture> prevImg = button->image;
                    button->image = (button->imageHandle != AssetHandle(0))
                        ? assetManager->GetAsset<Texture>(button->imageHandle)
                        : nullptr;
                    if (prevImg != button->image)
                        button->MarkLayoutDirty();
                }

                if (button->label)
                {
                    Ref<Font> prevFont = button->label->font;
                    button->label->font = (assetManager && button->label->fontHandle != AssetHandle(0))
                        ? assetManager->GetAsset<Font>(button->label->fontHandle)
                        : nullptr;
                    if (!button->label->font)
                        button->label->font = Renderer::GetDefaultFont();
                    const bool isFontReady = (button->label->font && button->label->font->IsReady());
                    if (prevFont != button->label->font || button->label->fontReadyAtLastLayout != isFontReady)
                    {
                        button->label->fontReadyAtLastLayout = isFontReady;
                        button->label->MarkLayoutDirty();
                    }
                }
            }
            else if (Ref<WidgetLabel> label = item->As<WidgetLabel>())
            {
                Ref<Font> prevFont = label->font;
                label->font = (assetManager && label->fontHandle != AssetHandle(0))
                    ? assetManager->GetAsset<Font>(label->fontHandle)
                    : nullptr;
                if (!label->font)
                    label->font = Renderer::GetDefaultFont();
                const bool isFontReady = (label->font && label->font->IsReady());
                if (prevFont != label->font || label->fontReadyAtLastLayout != isFontReady)
                {
                    label->fontReadyAtLastLayout = isFontReady;
                    label->MarkLayoutDirty();
                }
            }
            else if (Ref<WidgetImage> img = item->As<WidgetImage>())
            {
                if (assetManager)
                {
                    Ref<Texture> prevImg = img->image;
                    img->image = (img->imageHandle != AssetHandle(0))
                        ? assetManager->GetAsset<Texture>(img->imageHandle)
                        : nullptr;
                    if (prevImg != img->image)
                        img->MarkLayoutDirty();
                }
            }

            for (const Ref<IWidgetItem> &child : item->children)
            {
                ResolveCanvasAssetsRecursive(child, assetManager);
            }
        }

        static void MeasureCanvasItemsRecursive(const Ref<IWidgetItem> &item)
        {
            if (!item || !item->IsVisible())
                return;

            for (const Ref<IWidgetItem> &child : item->children)
            {
                MeasureCanvasItemsRecursive(child);
            }
            item->Measure();
        }

        static void ClearCanvasDirtyRecursive(const Ref<IWidgetItem> &item)
        {
            if (!item)
                return;

            item->m_DirtyLayout = false;
            item->m_DirtyPaint = false;
            for (const Ref<IWidgetItem> &child : item->children)
            {
                ClearCanvasDirtyRecursive(child);
            }
        }
    }

    WidgetContainer *WidgetCanvas::CreateRoot(uint32_t width, uint32_t height)
    {
        if (!m_Root)
        {
            m_ViewportSize = { width, height };
            const WidgetID wID = GetNextItemId();
            m_Root = CreateRef<WidgetContainer>(wID);
            m_Root->SetPosition(glm::vec2(0.0f));
            m_Root->SetSize(glm::vec2(static_cast<float>(width), static_cast<float>(height)));
            m_Root->layout.flex.direction = FlexDirection::Column;
            m_Root->layout.flex.justifyContent = JustifyContent::SpaceBetween;
            m_WidgetItems[wID] = m_Root;
        }

        return m_Root.get();
    }

    void WidgetCanvas::UpdateLayout(uint32_t width, uint32_t height)
    {
        SetViewportSize(width, height);
        WidgetContainer *root = GetRoot();
        if (!root)
        {
            root = CreateRoot(width, height);
        }
        if (!root)
        {
            return;
        }

        Ref<IWidgetItem> rootItem = root->As<IWidgetItem>();
        ResolveCanvasAssetsRecursive(rootItem, AssetManager::GetInstance());

        if (root->m_DirtyLayout)
        {
            MeasureCanvasItemsRecursive(rootItem);
            root->Arrange(Rect(0.0f, 0.0f, static_cast<float>(width), static_cast<float>(height)));
            ClearCanvasDirtyRecursive(rootItem);
        }
    }

    bool WidgetCanvas::RemoveItem(WidgetID id)
    {
        const auto it = m_WidgetItems.find(id);
        if (it == m_WidgetItems.end())
        {
            return false;
        }

        const Ref<IWidgetItem> item = it->second;
        if (!item)
        {
            return false;
        }

        IWidgetItem *parentPtr = item->parent;

        // Recursive lambda to collect and remove item and all descendant children from m_WidgetItems
        std::function<void(const Ref<IWidgetItem> &)> removeSubtree = [&](const Ref<IWidgetItem> &node)
        {
            if (!node)
                return;

            for (const Ref<IWidgetItem> &child : node->children)
            {
                removeSubtree(child);
            }

            m_WidgetItems.erase(node->id);
        };

        if (parentPtr)
        {
            auto &siblings = parentPtr->children;
            siblings.erase(std::remove_if(siblings.begin(), siblings.end(), [&](const Ref<IWidgetItem> &child)
            {
                return child.get() == item.get();
            }), siblings.end());

            parentPtr->MarkLayoutDirty();
            parentPtr->MarkPaintDirty();
        }

        if (m_Root && m_Root.get() == item.get())
        {
            m_Root = nullptr;
        }

        removeSubtree(item);

        if (m_Root)
        {
            m_Root->MarkLayoutDirty();
            m_Root->MarkPaintDirty();
        }

        SetDirtyFlag(true);
        return true;
    }

    Ref<IWidgetItem> WidgetCanvas::FindItemByName(const std::string &itemName) const
    {
        if (itemName.empty())
            return nullptr;

        for (const auto &[_, item] : m_WidgetItems)
        {
            if (item && item->name == itemName)
                return item;
        }
        return nullptr;
    }

    // -------------------------------------------------------------------------
    // RmlUi DOM Bridge
    // -------------------------------------------------------------------------
    namespace
    {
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

        // Flush pending mutations queued before the document loaded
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

        // Attach event listeners for all registered callbacks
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
