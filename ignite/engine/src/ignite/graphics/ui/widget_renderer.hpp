// Copyright (c) 2026 Evangelion Manuhutu

#pragma once
#ifndef IGN_WIDGET_RENDERER_HPP
#define IGN_WIDGET_RENDERER_HPP

#include "ignite/core/types.hpp"
#include "ignite/core/device/device_manager.hpp"

#include <glm/glm.hpp>
#include <cstdint>
#include <string>
#include <vector>

namespace Rml
{
    class Context;
    class ElementDocument;
}

namespace ignite
{
    class WidgetCanvas;
    class RenderTarget;
    class Texture;
    enum class WidgetScaleMode : uint8_t;

    class IGN_API WidgetRenderer
    {
    public:
        WidgetRenderer(uint32_t width, uint32_t height);
        ~WidgetRenderer();

        void SetActiveWidget(const Ref<WidgetCanvas> &widget) { m_ActiveWidget = widget; }
        void SetPrimaryGameContext(bool isPrimary);
        void SetMousePosition(uint32_t mouseX, uint32_t mouseY);
        void SetMouseHovered(bool hovered);
        void SetPreviewInteractionEnabled(bool enabled) { m_PreviewInteractionEnabled = enabled; }
        bool IsPreviewInteractionEnabled() const { return m_PreviewInteractionEnabled; }
        void ProcessMouseWheel(float wheelX, float wheelY);
        void SetCanvasSize(uint32_t width, uint32_t height);
        void SetDpiScale(float dpiScale);
        float GetDpiScale() const { return m_DpiScale; }
        void SetViewMatrix(const glm::mat4 &view) { m_View = view; }

        Rml::Context *GetRmlContext() const { return m_RmlContext; }
        Rml::ElementDocument *GetRmlDocument() const;
        std::vector<Rml::ElementDocument *> GetRmlDocuments() const;

        void Update(float deltaTime);
        void Render(nri::CommandBuffer *cmd, RenderTarget *fb, Texture *sceneBackdropTex = nullptr, Texture *sceneBackdropBlurredTex = nullptr);
        void Resize(uint32_t width, uint32_t height);

        static Ref<WidgetRenderer> Create(uint32_t width, uint32_t height);
        static void ClearCache();

        static float ComputeEffectiveDpRatio(
            WidgetScaleMode mode,
            uint32_t viewportWidth,
            uint32_t viewportHeight,
            uint32_t refWidth,
            uint32_t refHeight,
            float dpiScale,
            float matchWidthOrHeight,
            float minUiScale,
            float maxUiScale);

        static std::string NormalizeHtmlToRml(const std::string &src);
        static std::string ConvertCssPxToDp(const std::string &rcss, bool preserveOnePxBorders = true);

        const uint32_t &GetWidth() const { return m_Width; }
        const uint32_t &GetHeight() const { return m_Height; }
        uint32_t GetCanvasWidth() const { return m_CanvasWidth > 0 ? m_CanvasWidth : m_Width; }
        uint32_t GetCanvasHeight() const { return m_CanvasHeight > 0 ? m_CanvasHeight : m_Height; }

    private:
        struct WidgetRenderLayer
        {
            Ref<WidgetCanvas> widget;
            bool blocksWidgetsBelow = false;
        };

        struct LoadedRmlLayer
        {
            WeakRef<WidgetCanvas> canvas;
            Rml::ElementDocument *document = nullptr;
            uint64_t revision = 0;
        };

        void BuildRenderLayers();
        void CloseLoadedLayers();

        uint32_t m_Width = 1;
        uint32_t m_Height = 1;
        uint32_t m_CanvasWidth = 0;
        uint32_t m_CanvasHeight = 0;
        float m_DpiScale = 1.0f;

        uint32_t m_MouseX = 0;
        uint32_t m_MouseY = 0;

        Ref<WidgetCanvas> m_ActiveWidget = nullptr;
        std::vector<WidgetRenderLayer> m_RenderLayers;
        std::vector<LoadedRmlLayer> m_LoadedLayers;

        Rml::Context *m_RmlContext = nullptr;
        std::string m_RmlContextName;
        uint64_t m_LoadedHotReloadGen = 0;
        bool m_IsPrimaryGameContext = false;
        bool m_MouseHovered = true;
        bool m_PrevMouseHovered = false;
        bool m_PreviewInteractionEnabled = false;
        bool m_PrevMouseButtons[3] = { false, false, false };

        glm::mat4 m_Projection = glm::mat4(1.0f);
        glm::mat4 m_RmlProjection = glm::mat4(1.0f);
        glm::mat4 m_View = glm::mat4(1.0f);
    };
}

#endif
