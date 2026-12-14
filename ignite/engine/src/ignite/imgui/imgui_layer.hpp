// Copyright (c) 2026 Evangelion Manuhutu

#pragma once
#ifndef IGN_IMGUI_LAYER_HPP
#define IGN_IMGUI_LAYER_HPP

#include "ignite/core/base.hpp"
#include "ignite/core/types.hpp"
#include "ignite/core/device/device_manager.hpp"
#include "imgui_nri.hpp"
#include "ignite/core/input/event.hpp"
#include "ignite/core/layer.hpp"
#include "ignite/core/input/app_event.hpp"
#include "ignite/core/buffer.hpp"

#include <SDL3/SDL.h>
#include <mutex>

namespace ignite
{
    class ShaderFactory;
    class RenderTarget;

    class GuiFont
    {
    public:
        GuiFont();
        GuiFont(float size);
        GuiFont(Buffer buffer, bool isCompressed, float size);

        [[nodiscard]]
        bool HasFontData() const { return !m_Buffer.IsEmpty(); }
        ImFont *GetScaledFont() const { return m_ImFont; }

    protected:
        friend class ImGuiLayer;
        Buffer m_Buffer;

        bool const m_IsDefault;
        bool const m_IsCompressed;
        float const m_SizeAtDefaultScale;
        ImFont *m_ImFont = nullptr;

        void CreateScaledFont(float displayScale);
        void ReleaseScaledFont();
    };

    class IGN_API ImGuiLayer : public Layer
    {
    public:
        virtual ~ImGuiLayer() = default;

        ImGuiLayer(DeviceManager *deviceManager);
        void OnAttach() override;
        void OnDetach() override;

        void BeginFrame();
        void EndFrame(RenderTarget *framebuffer, bool clearTarget = false);
        void RenderPlatformWindows();
        void SyncImeOnMainThread();

        void PollEvent(const SDL_Event &event);

        void SetBlock(bool block)
        {
            if (block && !m_BlockEvents)
            {
                ImGuiIO &io = ImGui::GetIO();
                for (int i = 0; i < 5; ++i)
                    io.AddMouseButtonEvent(i, false);
            }
            m_BlockEvents = block;
        }

        void OnEvent(Event &event) override;
        bool OnFramebufferResize(FramebufferResizeEvent &event) const;
        bool OnDPIScaleChanged(WindowDPIScaleChangedEvent &event);

        [[nodiscard]] bool WantCaptureMouse() const;
        [[nodiscard]] bool WantCaptureKeyboard() const;

    private:
        Scope<ImGui_NRI> imguiNRI;
        Ref<GuiFont> m_Font;

        bool m_SupportExplicitDisplayScaling;
        bool m_BeginFrameCalled = false;
        bool m_BlockEvents = false;
        bool m_FontsBuilt = false;

        DeviceManager *m_DeviceManager = nullptr;

        ImGuiStyle m_OriginalStyle;
        float m_CurrentDPIScale = 1.0f;

        static void PlatformSetImeData(ImGuiContext *ctx, ImGuiViewport *viewport, ImGuiPlatformImeData *data);

        std::mutex m_ImeMutex;
        ImGuiPlatformImeData m_PendingImeData = {};
        bool m_PendingImeDirty = false;
        SDL_Window *m_ImeWindow = nullptr;
        static ImGuiLayer *s_ImeInstance;
    };
}

#endif
