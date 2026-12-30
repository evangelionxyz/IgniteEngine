// Copyright (c) 2026 Evangelion Manuhutu

#pragma once
#ifndef IGN_RMLUI_PREVIEW_SESSION_HPP
#define IGN_RMLUI_PREVIEW_SESSION_HPP

#include "ignite/core/base.hpp"
#include "ignite/core/types.hpp"
#include "ignite/graphics/ui/rmlui_nri_backend.hpp"
#include "ignite/graphics/ui/widget_canvas.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace nri
{
    struct CommandAllocator;
    struct CommandBuffer;
    struct Fence;
}

namespace ignite
{
    class RenderTarget;
    class Texture;
    class UIDataModelManager;
    class WidgetRenderer;

    /// Isolated offscreen RmlUi live preview session for the UI Studio editor panel.
    /// Supports in-memory HTML/RML + CSS/RCSS hot reload, resolution/DPI/scale-mode
    /// simulation, interactive pointer input, element picking, DOM tree export, and
    /// reload-scoped diagnostics capture.
    class IGN_API RmlUiPreviewSession
    {
    public:
        struct Settings
        {
            uint32_t width = 1280;
            uint32_t height = 720;
            float dpiScale = 1.0f;
            WidgetScaleMode scaleMode = WidgetScaleMode::ScaleToReferenceResolution;
            uint32_t refWidth = 1920;
            uint32_t refHeight = 1080;
            float matchWidthOrHeight = 0.5f;
            float minUiScale = 0.85f;
            float maxUiScale = 2.0f;
            int backdrop = 0; // 0 = Dark, 1 = Slate, 2 = Light, 3 = Mid, 4 = Checkerboard, 5 = Live Scene
            bool debuggerVisible = false;
        };

        RmlUiPreviewSession();
        ~RmlUiPreviewSession();

        void SetSources(
            const std::string &rmlSource,
            const std::string &rcssSource,
            const std::string &baseDir,
            const std::string &docPath);

        void ApplySettingsJson(const std::string &jsonStr);
        const Settings &GetSettings() const { return m_Settings; }

        void Update(float deltaTime);
        void Render(RenderTarget *outputRT);
        void Render(nri::CommandBuffer *cmd, RenderTarget *outputRT);

        void InjectMouseMove(float x, float y, bool hovered);
        bool InjectMouseButton(int rmlBtn, bool isDown, float x, float y);
        bool InjectMouseWheel(float dx, float dy);

        std::string PickElementJson(float x, float y);
        std::string GetDomTreeJson() const;
        std::string GetDiagnosticsJson() const;
        void ClearDiagnostics();

        void SetLiveSceneBackdropTexture(Texture *tex) { m_LiveSceneBackdropTex = tex; }
        std::string GetMockBindingsJson() const;
        void SetMockValueJson(const std::string &jsonStr);

        const Ref<WidgetRenderer> &GetWidgetRenderer() const { return m_Renderer; }
        const std::vector<RmlUiDiagnostic> &GetLastDiagnostics() const { return m_LastDiagnostics; }

    private:
        void EnsureInitialized();
        void SyncCanvasSettings();
        std::string BuildMergedRml(const std::string &rmlSource, const std::string &rcssSource, const std::string &docPath) const;

        Settings m_Settings{};
        Ref<WidgetCanvas> m_Canvas;
        Ref<WidgetRenderer> m_Renderer;
        Ref<RenderTarget> m_FallbackRT;

        std::string m_RawRml;
        std::string m_RawRcss;
        std::string m_BaseDir;
        std::string m_DocPath;

        float m_MouseX = 0.0f;
        float m_MouseY = 0.0f;
        bool m_MouseHovered = false;
        bool m_NeedsReload = false;

        std::vector<RmlUiDiagnostic> m_LastDiagnostics;
        std::unique_ptr<UIDataModelManager> m_MockDataModels;
        Texture *m_LiveSceneBackdropTex = nullptr;

        static constexpr uint32_t kCmdSlots = 4;
        struct CmdSlot
        {
            nri::CommandAllocator *allocator = nullptr;
            nri::CommandBuffer *cmd = nullptr;
            uint64_t fenceValue = 0;
        };
        CmdSlot m_CmdSlots[kCmdSlots];
        uint32_t m_ActiveCmdSlot = 0;
        nri::Fence *m_CmdFence = nullptr;
        uint64_t m_NextFenceValue = 1;
        void EnsureCommandResources();
        void DestroyCommandResources();
    };
}

#endif
