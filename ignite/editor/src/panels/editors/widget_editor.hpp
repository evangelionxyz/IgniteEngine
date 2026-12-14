// Copyright (c) 2026 Evangelion Manuhutu

#pragma once
#ifndef WIDGET_EDITOR_HPP
#define WIDGET_EDITOR_HPP

#include "ignite/graphics/renderer/asset_scene_renderer.hpp"
#include "imgui.h"

namespace ignite::UI
{
    struct AssetEditorData;
}

namespace ignite
{
    class EditorLayer;

    class WidgetEditor
    {
    public:
        // Convert a canvas-space coordinate to ImGui screen space.
        static ImVec2 CanvasToScreen(float cx, float cy, const ImVec2 &imagePos, const ImVec2 &imageSize, float canvasW, float canvasH);

        // Convert an ImGui screen-space coordinate to canvas space.
        static ImVec2 ScreenToCanvas(const ImVec2 &screenPos, const ImVec2 &imagePos, const ImVec2 &imageSize, float canvasW, float canvasH);

        // Full RmlUi widget editor window for AssetEditorPanel
        static void UIWidgetEditor(UI::AssetEditorData &assetData, EditorLayer *editorLayer, bool showInspectorInline = true);

        // Inspector details for Contextual InspectorPanel
        static void DrawInspector(UI::AssetEditorData &assetData, EditorLayer *editorLayer);
    };
}

#endif
