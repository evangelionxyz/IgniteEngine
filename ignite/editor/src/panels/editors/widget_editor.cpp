// Copyright (c) 2026 Evangelion Manuhutu

#include "pch.hpp"
#include "widget_editor.hpp"
#include "states.hpp"
#include "ext/editor_ui.hpp"
#include "panels/asset_editor_data.hpp"
#include "editor_layer.hpp"

#include "ignite/asset/asset_manager.hpp"
#include "ignite/graphics/texture.hpp"
#include "ignite/graphics/ui/game_ui_system.hpp"
#include "ignite/graphics/ui/widget_canvas.hpp"
#include "ignite/graphics/ui/widget_renderer.hpp"

#include <RmlUi/Core/Context.h>
#include <RmlUi/Core/Element.h>
#include <RmlUi/Core/ElementDocument.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <format>
#include <string>
#include <unordered_map>
#include <vector>

namespace ignite
{
    namespace
    {
        struct WidgetPreviewState
        {
            float zoom = 1.0f;
            glm::vec2 pan = { 0.0f, 0.0f };
            int aspectIndex = 1; // 16:9 default
            glm::vec2 canvasSize = { 1920.0f, 1080.0f };
            bool initializedView = false;
            bool interactivePreview = true;
            Rml::Element *selectedElement = nullptr;
            std::string selectedElementId;
            std::string selectedElementTag;
        };

        int InputTextStringCallback(ImGuiInputTextCallbackData *data)
        {
            if (data->EventFlag == ImGuiInputTextFlags_CallbackResize)
            {
                auto *str = static_cast<std::string *>(data->UserData);
                str->resize(static_cast<size_t>(data->BufTextLen));
                data->Buf = str->data();
            }
            return 0;
        }

        bool InputTextMultilineString(const char *label, std::string &str, const ImVec2 &size)
        {
            if (str.capacity() < 256)
                str.reserve(256);

            return ImGui::InputTextMultiline(
                label,
                str.data(),
                str.capacity() + 1,
                size,
                ImGuiInputTextFlags_CallbackResize | ImGuiInputTextFlags_AllowTabInput,
                InputTextStringCallback,
                &str);
        }

        std::string FormatDomElementLabel(Rml::Element *el)
        {
            if (!el)
                return "<null>";

            std::string label = "<" + el->GetTagName();
            if (!el->GetId().empty())
                label += "#" + el->GetId();
            const std::string cls = el->GetClassNames();
            if (!cls.empty())
                label += "." + cls;
            label += ">";
            return label;
        }

        void DrawDomTreeRecursive(Rml::Element *el, WidgetPreviewState &state)
        {
            if (!el)
                return;

            const int childCount = el->GetNumChildren();
            ImGuiTreeNodeFlags flags = ImGuiTreeNodeFlags_SpanAvailWidth | ImGuiTreeNodeFlags_OpenOnArrow | ImGuiTreeNodeFlags_DefaultOpen;
            if (childCount == 0)
                flags |= ImGuiTreeNodeFlags_Leaf;
            if (state.selectedElement == el)
                flags |= ImGuiTreeNodeFlags_Selected;

            const bool visible = el->IsVisible();
            if (!visible)
                ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.55f, 0.58f, 0.62f, 0.85f));

            const std::string label = FormatDomElementLabel(el);
            const bool opened = ImGui::TreeNodeEx(static_cast<const void *>(el), flags, "%s", label.c_str());

            if (!visible)
                ImGui::PopStyleColor();

            if (ImGui::IsItemClicked(ImGuiMouseButton_Left))
            {
                state.selectedElement = el;
                state.selectedElementId = el->GetId();
                state.selectedElementTag = el->GetTagName();
            }

            if (opened)
            {
                for (int i = 0; i < childCount; ++i)
                {
                    DrawDomTreeRecursive(el->GetChild(i), state);
                }
                ImGui::TreePop();
            }
        }

        bool IsElementInDocumentRecursive(Rml::Element *node, const Rml::Element *target)
        {
            if (!node || !target)
                return false;
            if (node == target)
                return true;
            const int count = node->GetNumChildren();
            for (int i = 0; i < count; ++i)
            {
                if (IsElementInDocumentRecursive(node->GetChild(i), target))
                    return true;
            }
            return false;
        }

        void DrawChildLayersSection(const Ref<WidgetCanvas> &widget, AssetManager *assetManager)
        {
            if (!widget)
                return;

            ImGui::TextDisabled("Drop .wdgt / .rml below to stack layers");
            if (ImGui::BeginDragDropTarget())
            {
                if (const ImGuiPayload *p = ImGui::AcceptDragDropPayload(DND_PAYLOAD_CONTENT_BROWSER_ITEM))
                {
                    if (p->Data && p->DataSize == sizeof(AssetHandle) && assetManager)
                    {
                        const AssetHandle dropped = *static_cast<const AssetHandle *>(p->Data);
                        const AssetType t = assetManager->GetMetaData(dropped).type;
                        if ((t == AssetType::Widget || t == AssetType::RmlDocument) && dropped != widget->handle)
                        {
                            WidgetChildEntry entry;
                            entry.handle = dropped;
                            entry.enabled = true;
                            entry.blockWidgetsBelow = false;
                            widget->GetChildWidgets().push_back(entry);
                            widget->MarkRmlDirty();
                            widget->SetDirtyFlag(true);
                        }
                    }
                }
                ImGui::EndDragDropTarget();
            }

            auto &children = widget->GetChildWidgets();
            int removeIdx = -1;
            for (int i = 0; i < static_cast<int>(children.size()); ++i)
            {
                WidgetChildEntry &child = children[i];
                ImGui::PushID(i);
                if (ImGui::Checkbox("##en", &child.enabled))
                {
                    widget->MarkRmlDirty();
                    widget->SetDirtyFlag(true);
                }
                ImGui::SameLine();
                const std::string name = assetManager
                    ? assetManager->GetAssetDisplayName(child.handle)
                    : std::format("Layer #{}", static_cast<uint64_t>(child.handle));
                ImGui::TextUnformatted(name.c_str());
                ImGui::SameLine();
                if (ImGui::SmallButton("X"))
                {
                    removeIdx = i;
                }
                ImGui::PopID();
            }

            if (removeIdx >= 0)
            {
                children.erase(children.begin() + removeIdx);
                widget->MarkRmlDirty();
                widget->SetDirtyFlag(true);
            }
        }
    }

    ImVec2 WidgetEditor::CanvasToScreen(float cx, float cy, const ImVec2 &imagePos, const ImVec2 &imageSize, float canvasW, float canvasH)
    {
        if (canvasW <= 0.0f || canvasH <= 0.0f)
            return imagePos;

        return { imagePos.x + (cx / canvasW) * imageSize.x, imagePos.y + (cy / canvasH) * imageSize.y };
    }

    ImVec2 WidgetEditor::ScreenToCanvas(const ImVec2 &screenPos, const ImVec2 &imagePos, const ImVec2 &imageSize, float canvasW, float canvasH)
    {
        if (imageSize.x <= 0.0f || imageSize.y <= 0.0f || canvasW <= 0.0f || canvasH <= 0.0f)
            return { 0.0f, 0.0f };

        const float u = (screenPos.x - imagePos.x) / imageSize.x;
        const float v = (screenPos.y - imagePos.y) / imageSize.y;
        return { u * canvasW, v * canvasH };
    }

    namespace
    {
        std::unordered_map<uint64_t, WidgetPreviewState> s_WidgetEditorState;
    }

    void WidgetEditor::UIWidgetEditor(UI::AssetEditorData &assetData, EditorLayer *editorLayer, bool showInspectorInline)
    {
        (void)editorLayer;

        if (!assetData.asset || !assetData.asset->IsReady())
        {
            auto assetManager = AssetManager::GetInstance();
            assetData.asset = assetManager ? assetManager->GetAsset(assetData.handle) : nullptr;
            if (!assetData.asset || !assetData.asset->IsReady())
            {
                UI::DrawCenteredText("Loading asset...");
                return;
            }
        }

        Ref<WidgetCanvas> widget = assetData.asset->As<WidgetCanvas>();
        if (!widget)
        {
            ImGui::Text("Invalid asset!");
            return;
        }

        auto assetManager = AssetManager::GetInstance();
        UI::EditorSceneData &sceneData = assetData.sceneData;

        const auto stateKey = static_cast<uint64_t>(assetData.handle);
        WidgetPreviewState &state = s_WidgetEditorState[stateKey];

        if (!state.initializedView)
        {
            const glm::uvec2 initialVp = widget->GetViewportSize();
            if (initialVp.x > 0 && initialVp.y > 0 && (initialVp.x != 1280 || initialVp.y != 720))
            {
                state.canvasSize = { static_cast<float>(initialVp.x), static_cast<float>(initialVp.y) };
            }
            else
            {
                const glm::uvec2 &refRes = widget->GetReferenceResolution();
                state.canvasSize = { static_cast<float>(refRes.x), static_cast<float>(refRes.y) };
            }
        }

        if (sceneData.sceneRenderer)
        {
            sceneData.sceneRenderer->SetPreviewWidget(widget);
        }

        std::vector<Rml::ElementDocument *> liveDocs;
        if (sceneData.sceneRenderer && sceneData.sceneRenderer->GetWidgetRenderer())
        {
            liveDocs = sceneData.sceneRenderer->GetWidgetRenderer()->GetRmlDocuments();
        }

        // Validate selected element pointer against live DOM documents
        if (state.selectedElement)
        {
            bool stillValid = false;
            for (Rml::ElementDocument *doc : liveDocs)
            {
                if (IsElementInDocumentRecursive(doc, state.selectedElement))
                {
                    stillValid = true;
                    break;
                }
            }
            if (!stillValid)
            {
                state.selectedElement = nullptr;
            }
        }

        // LEFT PANEL — RmlUi DOM Hierarchy & Child Layers
        if (ImGui::BeginChild("##widget_dom_hierarchy_panel", { 270.0f, 0.0f }, ImGuiChildFlags_Borders | ImGuiChildFlags_ResizeX))
        {
            if (ImGui::BeginChild("##widget_dom_tree", { 0.0f, -180.0f }, ImGuiChildFlags_ResizeY))
            {
                if (ImGui::BeginTabBar("##dom_tree_tab_bar"))
                {
                    if (ImGui::BeginTabItem("RmlUi DOM"))
                    {
                        if (liveDocs.empty())
                        {
                            ImGui::TextDisabled("No RmlUi document loaded.");
                            ImGui::TextDisabled("Set an RML Path or Inline RML.");
                        }
                        else
                        {
                            std::lock_guard<std::recursive_mutex> lock(GameUISystem::GetRmlMutex());
                            for (Rml::ElementDocument *doc : liveDocs)
                            {
                                DrawDomTreeRecursive(doc, state);
                            }
                        }
                        ImGui::EndTabItem();
                    }
                    ImGui::EndTabBar();
                }
            }
            ImGui::EndChild();

            if (ImGui::BeginChild("##widget_child_layers", { 0.0f, 0.0f }))
            {
                if (ImGui::BeginTabBar("##child_layers_tab_bar"))
                {
                    if (ImGui::BeginTabItem("Child Layers"))
                    {
                        DrawChildLayersSection(widget, assetManager);
                        ImGui::EndTabItem();
                    }
                    ImGui::EndTabBar();
                }
            }
            ImGui::EndChild();
        }
        ImGui::EndChild();

        ImGui::SameLine();

        // MIDDLE PANEL — Live RmlUi Preview
        const float previewWidth = showInspectorInline ? -420.0f : 0.0f;
        const ImGuiChildFlags previewFlags = showInspectorInline ? (ImGuiChildFlags_Borders | ImGuiChildFlags_ResizeX) : ImGuiChildFlags_Borders;
        ImGui::BeginChild("##widget_scene_preview", { previewWidth, 0.0f }, previewFlags, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
        {
            static const char *aspectRatioLabels[] = { "Free", "16:9", "16:10", "4:3", "21:9", "1:1" };
            static const float aspectRatioValues[] = { 0.0f, 16.0f / 9.0f, 16.0f / 10.0f, 4.0f / 3.0f, 21.0f / 9.0f, 1.0f };

            state.aspectIndex = std::clamp(state.aspectIndex, 0, static_cast<int>(IM_ARRAYSIZE(aspectRatioLabels)) - 1);
            ImGui::SetNextItemWidth(90.0f);
            if (ImGui::Combo("Aspect", &state.aspectIndex, aspectRatioLabels, IM_ARRAYSIZE(aspectRatioLabels)))
            {
                if (state.aspectIndex > 0)
                {
                    const float aspect = aspectRatioValues[state.aspectIndex];
                    state.canvasSize.y = std::round(std::max(state.canvasSize.x / aspect, 1.0f));
                }
            }

            ImGui::SameLine();
            ImGui::SetNextItemWidth(130.0f);
            if (ImGui::InputFloat2("Size", &state.canvasSize.x, "%.0f"))
            {
                state.canvasSize.x = std::max(state.canvasSize.x, 1.0f);
                state.canvasSize.y = std::max(state.canvasSize.y, 1.0f);
                state.aspectIndex = 0;
            }
            state.canvasSize.x = std::max(state.canvasSize.x, 1.0f);
            state.canvasSize.y = std::max(state.canvasSize.y, 1.0f);

            const float selectedAspect = aspectRatioValues[state.aspectIndex];
            ImVec2 logicalCanvasSize = { state.canvasSize.x, state.canvasSize.y };
            if (selectedAspect > 0.0f)
            {
                logicalCanvasSize.y = std::round(std::max(logicalCanvasSize.x / selectedAspect, 1.0f));
            }

            const float canvasW = std::max(logicalCanvasSize.x, 1.0f);
            const float canvasH = std::max(logicalCanvasSize.y, 1.0f);

            bool requestFitView = false;
            bool requestOneToOne = false;
            ImGui::SameLine();
            if (ImGui::Button("Fit"))
                requestFitView = true;
            ImGui::SameLine();
            if (ImGui::Button("1:1"))
                requestOneToOne = true;
            ImGui::SameLine();
            if (ImGui::Button("Reload"))
                widget->MarkRmlDirty();
            ImGui::SameLine();
            ImGui::Checkbox("Interact", &state.interactivePreview);
            ImGui::SameLine();
            ImGui::TextDisabled("%.0f%%", state.zoom * 100.0f);

            const ImVec2 previewRegionSize = ImGui::GetContentRegionAvail();
            const ImVec2 previewRegionPos = ImGui::GetCursorScreenPos();

            if (previewRegionSize.x > 32.0f && previewRegionSize.y > 32.0f)
            {
                if (!state.initializedView || requestFitView)
                {
                    const float fitX = std::max(previewRegionSize.x - 40.0f, 16.0f) / canvasW;
                    const float fitY = std::max(previewRegionSize.y - 40.0f, 16.0f) / canvasH;
                    state.zoom = std::clamp(std::min(fitX, fitY), 0.1f, 8.0f);
                    state.pan.x = std::round((previewRegionSize.x - canvasW * state.zoom) * 0.5f);
                    state.pan.y = std::round((previewRegionSize.y - canvasH * state.zoom) * 0.5f);
                    state.initializedView = true;
                }
                else if (requestOneToOne)
                {
                    state.zoom = 1.0f;
                    state.pan.x = std::round((previewRegionSize.x - canvasW) * 0.5f);
                    state.pan.y = std::round((previewRegionSize.y - canvasH) * 0.5f);
                }
            }

            sceneData.viewportWidth = std::max(1u, static_cast<uint32_t>(std::max(previewRegionSize.x, 1.0f) + 0.5f));
            sceneData.viewportHeight = std::max(1u, static_cast<uint32_t>(std::max(previewRegionSize.y, 1.0f) + 0.5f));

            if (sceneData.compositeRT && previewRegionSize.x > 1.0f && previewRegionSize.y > 1.0f)
            {
                Ref<Texture> previewTexture = sceneData.compositeRT->GetColorAttachment(0);

                const std::string previewBtnId = std::format("##widget_preview_{}", stateKey);
                ImGui::SetCursorScreenPos(previewRegionPos);
                ImGui::InvisibleButton(previewBtnId.c_str(), previewRegionSize,
                    ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonMiddle | ImGuiButtonFlags_MouseButtonRight);

                const bool isViewportHovered = ImGui::IsItemHovered();
                const bool isViewportActive = ImGui::IsItemActive();
                sceneData.viewportHovered = isViewportHovered;

                const ImVec2 mousePos = ImGui::GetMousePos();

                // Zoom with Mouse Wheel
                if (isViewportHovered && std::abs(ImGui::GetIO().MouseWheel) > 0.0001f && (!state.interactivePreview || ImGui::GetIO().KeyCtrl))
                {
                    const float previousZoom = state.zoom;
                    const float zoomFactor = std::pow(1.12f, ImGui::GetIO().MouseWheel);
                    state.zoom = std::clamp(state.zoom * zoomFactor, 0.1f, 8.0f);
                    if (state.zoom != previousZoom)
                    {
                        const ImVec2 prevImagePos = { previewRegionPos.x + state.pan.x, previewRegionPos.y + state.pan.y };
                        const ImVec2 prevImageSize = { canvasW * previousZoom, canvasH * previousZoom };
                        const ImVec2 uvAtMouse =
                        {
                            (mousePos.x - prevImagePos.x) / std::max(prevImageSize.x, 1.0f),
                            (mousePos.y - prevImagePos.y) / std::max(prevImageSize.y, 1.0f)
                        };
                        const ImVec2 newImageSize = { canvasW * state.zoom, canvasH * state.zoom };
                        state.pan.x = (mousePos.x - previewRegionPos.x) - uvAtMouse.x * newImageSize.x;
                        state.pan.y = (mousePos.y - previewRegionPos.y) - uvAtMouse.y * newImageSize.y;
                    }
                }

                // Pan with Middle Mouse, Right Mouse, or Space + Left Mouse
                const bool isSpacePanning = ImGui::IsKeyDown(ImGuiKey_Space) && ImGui::IsMouseDragging(ImGuiMouseButton_Left);
                const bool isPanning = (isViewportHovered || isViewportActive) &&
                    (ImGui::IsMouseDragging(ImGuiMouseButton_Middle) || ImGui::IsMouseDragging(ImGuiMouseButton_Right) || isSpacePanning);

                if (isPanning)
                {
                    state.pan.x += ImGui::GetIO().MouseDelta.x;
                    state.pan.y += ImGui::GetIO().MouseDelta.y;
                    ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
                }

                if (isViewportHovered && !ImGui::GetIO().WantTextInput && ImGui::IsKeyPressed(ImGuiKey_F))
                {
                    const float fitX = std::max(previewRegionSize.x - 40.0f, 16.0f) / canvasW;
                    const float fitY = std::max(previewRegionSize.y - 40.0f, 16.0f) / canvasH;
                    state.zoom = std::clamp(std::min(fitX, fitY), 0.1f, 8.0f);
                    state.pan.x = std::round((previewRegionSize.x - canvasW * state.zoom) * 0.5f);
                    state.pan.y = std::round((previewRegionSize.y - canvasH * state.zoom) * 0.5f);
                }

                const ImVec2 imagePos = { previewRegionPos.x + state.pan.x, previewRegionPos.y + state.pan.y };
                const ImVec2 scaledImageSize = { canvasW * state.zoom, canvasH * state.zoom };
                const ImVec2 canvasMouse = ScreenToCanvas(mousePos, imagePos, scaledImageSize, canvasW, canvasH);
                const bool isMouseOverCanvas = (mousePos.x >= imagePos.x && mousePos.x <= imagePos.x + scaledImageSize.x &&
                                                mousePos.y >= imagePos.y && mousePos.y <= imagePos.y + scaledImageSize.y);

                if (sceneData.sceneRenderer)
                {
                    const bool interactiveRml = state.interactivePreview && widget->HasRmlDocument();
                    sceneData.sceneRenderer->SetPreviewInteractionEnabled(interactiveRml);
                    if (interactiveRml && isViewportHovered && isMouseOverCanvas && !ImGui::GetIO().KeyCtrl)
                    {
                        const ImGuiIO &io = ImGui::GetIO();
                        if (io.MouseWheel != 0.0f || io.MouseWheelH != 0.0f)
                        {
                            sceneData.sceneRenderer->ProcessPreviewMouseWheel(io.MouseWheelH, io.MouseWheel);
                        }
                    }

                    sceneData.sceneRenderer->SetPreviewCanvasTransform(
                        static_cast<uint32_t>(canvasW),
                        static_cast<uint32_t>(canvasH),
                        state.pan,
                        state.zoom);

                    const float localMouseX = std::clamp(canvasMouse.x, 0.0f, std::max(canvasW - 1.0f, 0.0f));
                    const float localMouseY = std::clamp(canvasMouse.y, 0.0f, std::max(canvasH - 1.0f, 0.0f));
                    sceneData.sceneRenderer->SetPreviewMouseState(
                        static_cast<uint32_t>(localMouseX),
                        static_cast<uint32_t>(localMouseY),
                        isViewportHovered && isMouseOverCanvas);
                }

                if (ImGui::BeginDragDropTarget())
                {
                    if (const ImGuiPayload *p = ImGui::AcceptDragDropPayload(DND_PAYLOAD_CONTENT_BROWSER_ITEM))
                    {
                        if (p->Data && p->DataSize == sizeof(AssetHandle) && assetManager)
                        {
                            const AssetHandle dropped = *static_cast<const AssetHandle *>(p->Data);
                            const AssetMetaData meta = assetManager->GetMetaData(dropped);
                            if (meta.type == AssetType::RmlDocument)
                            {
                                widget->SetRmlDocumentPath(meta.filepath.generic_string());
                                widget->SetDirtyFlag(true);
                            }
                            else if (meta.type == AssetType::Widget && dropped != widget->handle)
                            {
                                WidgetChildEntry entry;
                                entry.handle = dropped;
                                entry.enabled = true;
                                entry.blockWidgetsBelow = false;
                                widget->GetChildWidgets().push_back(entry);
                                widget->MarkRmlDirty();
                                widget->SetDirtyFlag(true);
                            }
                        }
                    }
                    ImGui::EndDragDropTarget();
                }

                ImDrawList *drawList = ImGui::GetWindowDrawList();
                const ImVec2 clipMax = { previewRegionPos.x + previewRegionSize.x, previewRegionPos.y + previewRegionSize.y };
                drawList->PushClipRect(previewRegionPos, clipMax, true);
                drawList->AddRectFilled(previewRegionPos, clipMax, IM_COL32(20, 22, 26, 255));

                const ImVec2 canvasScreenMin = imagePos;
                const ImVec2 canvasScreenMax = { imagePos.x + scaledImageSize.x, imagePos.y + scaledImageSize.y };
                const ImVec2 visMin = { std::max(canvasScreenMin.x, previewRegionPos.x), std::max(canvasScreenMin.y, previewRegionPos.y) };
                const ImVec2 visMax = { std::min(canvasScreenMax.x, clipMax.x), std::min(canvasScreenMax.y, clipMax.y) };

                if (previewTexture && previewTexture->GetShaderResourceView()
                    && previewTexture->GetCurrentLayout() != nri::Layout::UNDEFINED
                    && visMax.x > visMin.x && visMax.y > visMin.y)
                {
                    const float rtW = std::max(1.0f, static_cast<float>(previewTexture->GetWidth()));
                    const float rtH = std::max(1.0f, static_cast<float>(previewTexture->GetHeight()));
                    const ImVec2 uv0 = { (visMin.x - previewRegionPos.x) / rtW, (visMin.y - previewRegionPos.y) / rtH };
                    const ImVec2 uv1 = { (visMax.x - previewRegionPos.x) / rtW, (visMax.y - previewRegionPos.y) / rtH };
                    drawList->AddImage(UI::GetTextureID(previewTexture), visMin, visMax, uv0, uv1);
                }

                drawList->AddRect(canvasScreenMin, canvasScreenMax, IM_COL32(95, 105, 120, 180), 0.0f, 0, 1.0f);

                if (state.selectedElement)
                {
                    const Rml::Vector2f absPos = state.selectedElement->GetAbsoluteOffset(Rml::BoxArea::Border);
                    const Rml::Vector2f boxSize = state.selectedElement->GetBox().GetSize(Rml::BoxArea::Border);
                    const ImVec2 elMin = CanvasToScreen(absPos.x, absPos.y, imagePos, scaledImageSize, canvasW, canvasH);
                    const ImVec2 elMax = CanvasToScreen(absPos.x + boxSize.x, absPos.y + boxSize.y, imagePos, scaledImageSize, canvasW, canvasH);
                    drawList->AddRect(elMin, elMax, IM_COL32(59, 130, 246, 230), 0.0f, 0, 2.0f);
                }

                if (isViewportHovered)
                {
                    const std::string cursorInfo = std::format("Canvas: ({:.0f}, {:.0f})", canvasMouse.x, canvasMouse.y);
                    drawList->AddText({ previewRegionPos.x + 8.0f, clipMax.y - 22.0f }, IM_COL32(180, 195, 210, 200), cursorInfo.c_str());
                }

                drawList->PopClipRect();
            }
            else
            {
                ImGui::Dummy(previewRegionSize);
            }
        }
        ImGui::EndChild();

        if (!showInspectorInline)
            return;

        ImGui::SameLine();

        // RIGHT PANEL — RmlUi Document & Source Editors
        if (ImGui::BeginChild("##widget_details", { 0.0f, 0.0f }, ImGuiChildFlags_Borders))
        {
            DrawInspector(assetData, editorLayer);
        }
        ImGui::EndChild();
    }

    void WidgetEditor::DrawInspector(UI::AssetEditorData &assetData, EditorLayer *editorLayer)
    {
        (void)editorLayer;
        if (!assetData.asset || !assetData.asset->IsReady())
        {
            ImGui::TextDisabled("Loading widget...");
            return;
        }
        Ref<WidgetCanvas> widget = assetData.asset->As<WidgetCanvas>();
        if (!widget)
            return;

        auto assetManager = AssetManager::GetInstance();
        UI::EditorSceneData &sceneData = assetData.sceneData;
        WidgetPreviewState &state = s_WidgetEditorState[static_cast<uint64_t>(assetData.handle)];

        if (ImGui::BeginTabBar("##widget_details_tab_bar"))
            {
                if (ImGui::BeginTabItem("RmlUi Document"))
                {
                    bool enabled = widget->IsEnabled();
                    if (UI::DrawCheckbox("Enabled", &enabled))
                    {
                        widget->SetEnabled(enabled);
                        widget->SetDirtyFlag(true);
                    }

                    bool blocksBelow = widget->BlocksWidgetsBelow();
                    if (UI::DrawCheckbox("Blocks Widgets Below", &blocksBelow))
                    {
                        widget->SetBlocksWidgetsBelow(blocksBelow);
                        widget->SetDirtyFlag(true);
                    }

                    const char *scaleModes[] = {
                        "Constant Pixel Size",
                        "Scale To Reference Resolution",
                        "Scale DP With Viewport"
                    };
                    int scaleModeIdx = static_cast<int>(widget->GetScaleMode());
                    if (ImGui::Combo("Scale Mode", &scaleModeIdx, scaleModes, IM_ARRAYSIZE(scaleModes)))
                    {
                        widget->SetScaleMode(static_cast<WidgetScaleMode>(scaleModeIdx));
                        widget->SetDirtyFlag(true);
                    }

                    int refRes[2] = {
                        static_cast<int>(widget->GetReferenceResolution().x),
                        static_cast<int>(widget->GetReferenceResolution().y)
                    };
                    if (ImGui::InputInt2("Reference Resolution", refRes))
                    {
                        widget->SetReferenceResolution({
                            static_cast<uint32_t>(std::max(1, refRes[0])),
                            static_cast<uint32_t>(std::max(1, refRes[1]))
                        });
                        widget->SetDirtyFlag(true);
                    }

                    bool hotReload = GameUISystem::IsHotReloadEnabled();
                    if (UI::DrawCheckbox("Hot Reload (.rml/.rcss)", &hotReload))
                    {
                        GameUISystem::SetHotReloadEnabled(hotReload);
                    }

                    if (ImGui::Button("Toggle RmlUi Debugger"))
                    {
                        if (sceneData.sceneRenderer && sceneData.sceneRenderer->GetWidgetRenderer())
                        {
                            if (Rml::Context *ctx = sceneData.sceneRenderer->GetWidgetRenderer()->GetRmlContext())
                                GameUISystem::SetDebuggerContext(ctx);
                        }
                        GameUISystem::ToggleDebugger();
                    }

                    ImGui::Separator();

                    char rmlPathBuf[512] {};
                    std::strncpy(rmlPathBuf, widget->GetRmlDocumentPath().c_str(), sizeof(rmlPathBuf) - 1);
                    if (ImGui::InputText("RML Path", rmlPathBuf, sizeof(rmlPathBuf)))
                    {
                        widget->SetRmlDocumentPath(rmlPathBuf);
                        widget->SetDirtyFlag(true);
                    }
                    if (ImGui::BeginDragDropTarget())
                    {
                        if (const ImGuiPayload *p = ImGui::AcceptDragDropPayload(DND_PAYLOAD_CONTENT_BROWSER_ITEM))
                        {
                            if (p->Data && p->DataSize == sizeof(AssetHandle) && assetManager)
                            {
                                const AssetHandle dropped = *static_cast<const AssetHandle *>(p->Data);
                                const AssetMetaData meta = assetManager->GetMetaData(dropped);
                                if (meta.type == AssetType::RmlDocument)
                                {
                                    widget->SetRmlDocumentPath(meta.filepath.generic_string());
                                    widget->SetDirtyFlag(true);
                                }
                            }
                        }
                        ImGui::EndDragDropTarget();
                    }
                    if (!widget->GetRmlDocumentPath().empty())
                    {
                        ImGui::SameLine();
                        if (ImGui::SmallButton("Clear##RmlPath"))
                        {
                            widget->SetRmlDocumentPath("");
                            widget->SetDirtyFlag(true);
                        }
                    }

                    ImGui::SeparatorText("Inline RML");
                    std::string rmlSource = widget->GetRmlSource();
                    if (InputTextMultilineString("##InlineRmlSource", rmlSource, ImVec2(-1.0f, 180.0f)))
                    {
                        widget->SetRmlSource(rmlSource);
                        widget->SetDirtyFlag(true);
                    }

                    ImGui::SeparatorText("Inline RCSS");
                    std::string rmlStyle = widget->GetRmlStyleSheet();
                    if (InputTextMultilineString("##InlineRmlStyle", rmlStyle, ImVec2(-1.0f, 160.0f)))
                    {
                        widget->SetRmlStyleSheet(rmlStyle);
                        widget->SetDirtyFlag(true);
                    }

                    if (state.selectedElement)
                    {
                        ImGui::SeparatorText("Selected DOM Element");
                        ImGui::Text("Tag: %s", state.selectedElement->GetTagName().c_str());
                        if (!state.selectedElement->GetId().empty())
                            ImGui::Text("ID: #%s", state.selectedElement->GetId().c_str());
                        if (!state.selectedElement->GetClassNames().empty())
                            ImGui::Text("Classes: %s", state.selectedElement->GetClassNames().c_str());
                        const Rml::Vector2f absPos = state.selectedElement->GetAbsoluteOffset(Rml::BoxArea::Border);
                        const Rml::Vector2f boxSize = state.selectedElement->GetBox().GetSize(Rml::BoxArea::Border);
                        ImGui::Text("Bounds: (%.1f, %.1f) %.1f x %.1f", absPos.x, absPos.y, boxSize.x, boxSize.y);
                        ImGui::Text("Visible: %s", state.selectedElement->IsVisible() ? "true" : "false");
                    }

                    ImGui::EndTabItem();
                }
                ImGui::EndTabBar();
            }
    }
}
