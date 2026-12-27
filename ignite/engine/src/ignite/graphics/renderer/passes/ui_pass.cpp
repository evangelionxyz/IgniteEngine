// Copyright (c) 2026 Evangelion Manuhutu

#include "ignite_pch.hpp"
#include "scene_renderer_internal.hpp"
#include "ignite/graphics/ui/widget_canvas.hpp"

namespace ignite
{
    void SceneRenderer::UIPass(nri::CommandBuffer *cmd, ICamera *camera, RenderTarget *framebuffer, FrameContext *frameContext)
    {
        IGN_PROFILE_FUNCTION();
        (void)frameContext;

        if (!m_Scene || !framebuffer)
            return;

        const uint32_t width = std::max(1u, framebuffer->GetWidth());
        const uint32_t height = std::max(1u, framebuffer->GetHeight());
        const float dpiScale = GetCameraDpiScale(camera);
        Ref<CameraRenderTarget> target = GetRenderTarget(camera);

        // Clear widgetRT inside the RenderGraph-tracked UIPass so barriers precede clear and composite.
        framebuffer->SetClearColorAttachmentFloat(glm::vec4(0.0f), 0);
        framebuffer->SetClearDepthAttachment(1.0f, 0);
        framebuffer->BeginRendering(cmd, true, framebuffer->HasDepthAttachment());
        framebuffer->EndRendering(cmd);

        // Set root widget
        if (auto rootWidget = m_Scene->GetRootWidget())
        {
            static bool s_LoggedFirstWidget = false;
            if (!s_LoggedFirstWidget)
            {
                LOG_INFO("[UIPass] First rootWidget render: {} ({}x{})", rootWidget->GetRmlDocumentPath(), width, height);
                s_LoggedFirstWidget = true;
            }
            m_WidgetRenderer->SetActiveWidget(rootWidget);

            if (m_WidgetRenderer->GetWidth() != width || m_WidgetRenderer->GetHeight() != height)
            {
                m_WidgetRenderer->Resize(width, height);
            }

            uint32_t mouseX = 0;
            uint32_t mouseY = 0;
            bool isHovered = false;
            bool useOverride = false;

            // Check per-camera input map first
            auto it = m_CameraInputStates.find(camera);
            if (it != m_CameraInputStates.end() && it->second.useOverride)
            {
                mouseX = it->second.mouseX;
                mouseY = it->second.mouseY;
                isHovered = it->second.hovered;
                useOverride = true;
            }
            else
            {
                // Fallback to legacy Editor/Gameplay mouse state
                bool isGameCamera = false;
                if (m_Scene)
                {
                    if (Entity primaryCamera = m_Scene->GetPrimaryCamera())
                    {
                        const auto &cc = primaryCamera.GetComponent<CameraComponent>();
                        if (camera == &cc.camera)
                        {
                            isGameCamera = true;
                        }
                    }
                }

                useOverride = isGameCamera ? m_UseGameplayWidgetMouseOverride : m_UseEditorWidgetMouseOverride;
                if (useOverride)
                {
                    mouseX = isGameCamera ? m_GameplayWidgetMouseX : m_EditorWidgetMouseX;
                    mouseY = isGameCamera ? m_GameplayWidgetMouseY : m_EditorWidgetMouseY;
                    isHovered = isGameCamera ? m_GameplayWidgetMouseHovered : m_EditorWidgetMouseHovered;
                }
            }

            if (useOverride)
            {
                m_WidgetRenderer->SetMouseHovered(isHovered);
                if (isHovered)
                {
                    m_WidgetRenderer->SetMousePosition(mouseX, mouseY);
                }
                else
                {
                    constexpr auto offscreen = std::numeric_limits<uint32_t>::max() / 2u;
                    m_WidgetRenderer->SetMousePosition(offscreen, offscreen);
                }
            }
            else
            {
                m_WidgetRenderer->SetMouseHovered(true);
                const glm::ivec2 mousePos = glm::max(InputSystem::GetMousePosition(), glm::ivec2(0));
                m_WidgetRenderer->SetMousePosition(mousePos.x, mousePos.y);
            }

            m_WidgetRenderer->SetDpiScale(dpiScale);
            m_WidgetRenderer->Update(Application::GetDeltaTime());
            m_WidgetRenderer->Render(cmd, framebuffer);
        }

        // Screen-space TextComponents and queued debug screen texts
        if (m_ScreenTextRenderer2D && m_Scene->registry)
        {
            bool hasScreenItems = !m_Scene->GetDebugScreenTexts().empty();
            if (!hasScreenItems)
            {
                auto textView = m_Scene->registry->view<TransformComponent, RenderingComponent, TextComponent>();
                for (entt::entity e : textView)
                {
                    const auto &[tr, rc, text] = m_Scene->registry->get<TransformComponent, RenderingComponent, TextComponent>(e);
                    if (rc.visible && text.screenSpace && !text.text.empty())
                    {
                        hasScreenItems = true;
                        break;
                    }
                }
            }

            if (hasScreenItems)
            {
                Ref<ConstantBuffer> &camBuf = target ? target->screenCameraBuffer : m_ScreenCameraBuffer;
                if (!camBuf)
                {
                    camBuf = ConstantBuffer::Create(sizeof(CameraBufferData), false, 1, "[SceneRenderer] Per-Viewport Screen Text Camera");
                }

                CameraBufferData screenCamData;
                screenCamData.viewProjection = glm::ortho(0.0f, static_cast<float>(width), static_cast<float>(height), 0.0f, -1.0f, 1.0f);
                screenCamData.view = glm::mat4(1.0f);
                screenCamData.position = glm::vec4(0.0f, 0.0f, 0.0f, 1.0f);
                camBuf->SetData(&screenCamData, sizeof(screenCamData));

                m_ScreenTextRenderer2D->Begin(cmd);

                auto textView = m_Scene->registry->view<TransformComponent, RenderingComponent, TextComponent>();
                for (entt::entity e : textView)
                {
                    const auto &[tr, rc, text] = m_Scene->registry->get<TransformComponent, RenderingComponent, TextComponent>(e);
                    if (!rc.visible || !text.screenSpace || text.text.empty())
                        continue;

                    Ref<Font> font = text.fontHandle != AssetHandle(0) ? ResolveAsset<Font>(text.fontHandle) : nullptr;
                    if (!font)
                        font = Renderer::GetDefaultFont();
                    if (!font || (!font->HasFontData() && !font->IsReady()))
                        continue;

                    glm::vec4 textColor = text.color;
                    if (text.material2dHandle != AssetHandle(0))
                    {
                        if (auto material2d = ResolveAsset<Material2D>(text.material2dHandle))
                        {
                            textColor = text.color + material2d->data.baseColor;
                        }
                    }

                    const uint32_t objectID = static_cast<uint32_t>(static_cast<uint64_t>(m_Scene->registry->get<IDComponent>(e).uuid));
                    const float scaleFactor = std::max(std::abs(tr.world.scale.x), 0.01f);
                    const float physPxSize = std::max(text.fontSize * scaleFactor * dpiScale, 8.0f);
                    const float rotZ = glm::eulerAngles(tr.world.rotation).z;

                    m_ScreenTextRenderer2D->DrawString2D(
                        text.text,
                        font,
                        physPxSize,
                        textColor,
                        glm::vec2(tr.world.translation.x, tr.world.translation.y),
                        text.kerning * dpiScale,
                        text.lineSpacing * dpiScale,
                        objectID,
                        text.centerAlign,
                        rotZ,
                        m_TAAFrameIndex);
                }

                if (Ref<Font> debugFont = Renderer::GetDefaultFont(); debugFont && (debugFont->HasFontData() || debugFont->IsReady()))
                {
                    for (const auto &item : m_Scene->GetDebugScreenTexts())
                    {
                        if (item.text.empty())
                            continue;

                        const float physPxSize = std::max(item.fontSize * dpiScale, 8.0f);
                        m_ScreenTextRenderer2D->DrawString2D(
                            item.text,
                            debugFont,
                            physPxSize,
                            item.color,
                            item.position * dpiScale,
                            0.0f,
                            0.0f,
                            0xFFFFFFFFu,
                            item.center,
                            0.0f,
                            m_TAAFrameIndex);
                    }
                }

                m_ScreenTextRenderer2D->Flush(framebuffer, camBuf->GetDescriptor(), false);
                m_ScreenTextRenderer2D->End();
            }
        }
    }


}
