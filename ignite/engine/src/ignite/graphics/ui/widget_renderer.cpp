// Copyright (c) 2026 Evangelion Manuhutu

#include "ignite_pch.hpp"

#include "widget_renderer.hpp"
#include "game_ui_system.hpp"
#include "rmlui_nri_backend.hpp"
#include "widget_canvas.hpp"

#include "ignite/asset/asset_manager.hpp"
#include "ignite/core/input/input_system.hpp"
#include "ignite/graphics/render_target.hpp"

#include <glm/gtc/matrix_transform.hpp>
#include <RmlUi/Core/Context.h>
#include <RmlUi/Core/Core.h>
#include <RmlUi/Core/ElementDocument.h>
#include <RmlUi/Core/Factory.h>
#include <RmlUi/Core/Input.h>
#include <RmlUi/Core/StyleSheetContainer.h>

#include <algorithm>
#include <atomic>
#include <cctype>
#include <fstream>
#include <functional>
#include <sstream>
#include <unordered_set>

namespace ignite
{
    namespace
    {
        static std::string NormalizeHtmlToRmlImpl(const std::string &src)
        {
            std::string out = src;
            auto replaceInsensitive = [](std::string &s, const std::string &from, const std::string &to)
            {
                if (from.empty())
                    return;
                std::string lower;
                lower.reserve(s.size());
                for (unsigned char ch : s)
                    lower.push_back(static_cast<char>(std::tolower(ch)));
                std::string lowerFrom;
                lowerFrom.reserve(from.size());
                for (unsigned char ch : from)
                    lowerFrom.push_back(static_cast<char>(std::tolower(ch)));

                size_t pos = 0;
                while ((pos = lower.find(lowerFrom, pos)) != std::string::npos)
                {
                    s.replace(pos, from.size(), to);
                    lower.replace(pos, from.size(), to);
                    pos += to.size();
                }
            };
            replaceInsensitive(out, "<!doctype html>", "");
            replaceInsensitive(out, "<html", "<rml");
            replaceInsensitive(out, "</html>", "</rml>");
            replaceInsensitive(out, "rel=\"stylesheet\"", "type=\"text/rcss\"");
            replaceInsensitive(out, "rel='stylesheet'", "type=\"text/rcss\"");
            replaceInsensitive(out, "type=\"text/css\"", "type=\"text/rcss\"");
            replaceInsensitive(out, "type='text/css'", "type=\"text/rcss\"");
            return out;
        }

        static bool IsHtmlFilePath(const std::string &path)
        {
            std::string lower;
            lower.reserve(path.size());
            for (unsigned char ch : path)
                lower.push_back(static_cast<char>(std::tolower(ch)));
            return lower.ends_with(".html") || lower.ends_with(".htm");
        }

        static const char *kFallbackRmlUaRcss = R"rcss(
body, div, p, h1, h2, h3, h4, h5, h6,
section, header, footer, main, nav, article, aside,
ul, ol, li, form, hr, tabset, tabs, button, input, select, textarea {
    box-sizing: border-box;
}
body, div, p, h1, h2, h3, h4, h5, h6,
section, header, footer, main, nav, article, aside,
ul, ol, li, form, hr, tabset, tabs {
    display: block;
}
button { display: inline-block; cursor: pointer; }
span, em, strong, a, label, b, i { display: inline; }
em { font-style: italic; }
b, strong { font-weight: bold; }
table { box-sizing: border-box; display: table; }
tr { box-sizing: border-box; display: table-row; }
td { box-sizing: border-box; display: table-cell; }
)rcss";

        static void ApplyDefaultUaStyleSheet(Rml::ElementDocument *doc)
        {
            if (!doc)
                return;

            Rml::SharedPtr<Rml::StyleSheetContainer> uaSheet = Rml::Factory::InstanceStyleSheetFile("resources/ui/rml_default.rcss");
            if (!uaSheet)
            {
                uaSheet = Rml::Factory::InstanceStyleSheetString(kFallbackRmlUaRcss);
            }
            if (!uaSheet)
                return;

            if (const Rml::StyleSheetContainer *docSheet = doc->GetStyleSheetContainer())
            {
                doc->SetStyleSheetContainer(uaSheet->CombineStyleSheetContainer(*docSheet));
            }
            else
            {
                doc->SetStyleSheetContainer(uaSheet);
            }
        }

        static int GetRmlModifiersFromInputSystem()
        {
            int mods = 0;
            if (InputSystem::IsKeyPressed(IGNITE_KEY_LCTRL) || InputSystem::IsKeyPressed(IGNITE_KEY_RCTRL))
                mods |= Rml::Input::KM_CTRL;
            if (InputSystem::IsKeyPressed(IGNITE_KEY_LSHIFT) || InputSystem::IsKeyPressed(IGNITE_KEY_RSHIFT))
                mods |= Rml::Input::KM_SHIFT;
            if (InputSystem::IsKeyPressed(IGNITE_KEY_LALT) || InputSystem::IsKeyPressed(IGNITE_KEY_RALT))
                mods |= Rml::Input::KM_ALT;
            return mods;
        }
    }

    WidgetRenderer::WidgetRenderer(uint32_t width, uint32_t height)
        : m_Width(std::max(1u, width))
        , m_Height(std::max(1u, height))
    {
        static std::atomic<uint64_t> s_NextContextId{ 1 };
        m_RmlContextName = "ignite_widget_ctx_" + std::to_string(s_NextContextId.fetch_add(1, std::memory_order_relaxed));

        m_Projection = glm::ortho(0.0f, static_cast<float>(m_Width), static_cast<float>(m_Height), 0.0f);
        m_RmlProjection = m_Projection;
    }

    WidgetRenderer::~WidgetRenderer()
    {
        if (GameUISystem::IsRmlInitialized() && m_RmlContext)
        {
            std::lock_guard<std::recursive_mutex> lock(GameUISystem::GetRmlMutex());
            CloseLoadedLayers();

            if (m_IsPrimaryGameContext)
            {
                GameUISystem::RegisterPrimaryContext(nullptr);
            }
            GameUISystem::OnContextDestroyed(m_RmlContext);
            Rml::RemoveContext(m_RmlContextName);
            m_RmlContext = nullptr;
        }
    }

    void WidgetRenderer::ClearCache()
    {
        RmlUiRenderInterface::ClearCache();
    }

    float WidgetRenderer::ComputeEffectiveDpRatio(
        WidgetScaleMode mode,
        uint32_t viewportWidth,
        uint32_t viewportHeight,
        uint32_t refWidth,
        uint32_t refHeight,
        float dpiScale,
        float matchWidthOrHeight,
        float minUiScale,
        float maxUiScale)
    {
        const float dpi = glm::clamp(dpiScale, 0.5f, 4.0f);
        if (mode == WidgetScaleMode::ConstantPixelSize)
            return dpi;

        const float logW = std::max(1.0f, static_cast<float>(std::max(1u, viewportWidth)) / dpi);
        const float logH = std::max(1.0f, static_cast<float>(std::max(1u, viewportHeight)) / dpi);
        const float sx = logW / static_cast<float>(std::max(1u, refWidth));
        const float sy = logH / static_cast<float>(std::max(1u, refHeight));
        const float m = glm::clamp(matchWidthOrHeight, 0.0f, 1.0f);
        const float rawScale = std::pow(sx, 1.0f - m) * std::pow(sy, m);
        const float clampedMin = glm::clamp(minUiScale, 0.25f, 4.0f);
        const float clampedMax = glm::clamp(maxUiScale, clampedMin, 4.0f);
        const float refScale = glm::clamp(rawScale, clampedMin, clampedMax);
        return glm::clamp(refScale * dpi, 0.5f, 4.0f);
    }

    std::string WidgetRenderer::NormalizeHtmlToRml(const std::string &src)
    {
        return NormalizeHtmlToRmlImpl(src);
    }

    std::string WidgetRenderer::ConvertCssPxToDp(const std::string &rcss, bool preserveOnePxBorders)
    {
        std::string out;
        out.reserve(rcss.size());
        const size_t n = rcss.size();
        bool inBlockComment = false;
        char inQuote = 0;

        for (size_t i = 0; i < n;)
        {
            if (inBlockComment)
            {
                if (i + 1 < n && rcss[i] == '*' && rcss[i + 1] == '/')
                {
                    out.append("*/", 2);
                    i += 2;
                    inBlockComment = false;
                }
                else
                {
                    out.push_back(rcss[i++]);
                }
                continue;
            }
            if (inQuote != 0)
            {
                const char ch = rcss[i++];
                out.push_back(ch);
                if (ch == '\\' && i < n)
                    out.push_back(rcss[i++]);
                else if (ch == inQuote)
                    inQuote = 0;
                continue;
            }
            if (i + 1 < n && rcss[i] == '/' && rcss[i + 1] == '*')
            {
                out.append("/*", 2);
                i += 2;
                inBlockComment = true;
                continue;
            }
            if (rcss[i] == '"' || rcss[i] == '\'')
            {
                inQuote = rcss[i];
                out.push_back(rcss[i++]);
                continue;
            }

            if (std::isdigit(static_cast<unsigned char>(rcss[i])) ||
                (rcss[i] == '.' && i + 1 < n && std::isdigit(static_cast<unsigned char>(rcss[i + 1]))))
            {
                const bool prevIsIdent = !out.empty() &&
                    (std::isalnum(static_cast<unsigned char>(out.back())) || out.back() == '_' || out.back() == '-');
                size_t j = i;
                bool sawDot = false;
                while (j < n && (std::isdigit(static_cast<unsigned char>(rcss[j])) || (!sawDot && rcss[j] == '.')))
                {
                    if (rcss[j] == '.') sawDot = true;
                    ++j;
                }
                const bool isPx = !prevIsIdent && (j + 1 < n) &&
                    std::tolower(static_cast<unsigned char>(rcss[j])) == 'p' &&
                    std::tolower(static_cast<unsigned char>(rcss[j + 1])) == 'x' &&
                    (j + 2 >= n || (!std::isalnum(static_cast<unsigned char>(rcss[j + 2])) && rcss[j + 2] != '_' && rcss[j + 2] != '-'));

                if (isPx)
                {
                    const std::string numStr = rcss.substr(i, j - i);
                    const double val = std::strtod(numStr.c_str(), nullptr);
                    out.append(numStr);
                    if (preserveOnePxBorders && std::abs(val - 1.0) < 1e-6)
                    {
                        out.append(rcss, j, 2);
                    }
                    else
                    {
                        out.append("dp", 2);
                    }
                    i = j + 2;
                    continue;
                }
            }

            out.push_back(rcss[i++]);
        }
        return out;
    }

    void WidgetRenderer::CloseLoadedLayers()
    {
        for (auto &loaded : m_LoadedLayers)
        {
            if (Ref<WidgetCanvas> canvas = loaded.canvas.lock())
            {
                canvas->DetachRmlDocument(loaded.document);
            }
            if (loaded.document)
            {
                loaded.document->Close();
                loaded.document = nullptr;
            }
        }
        m_LoadedLayers.clear();
    }

    Rml::ElementDocument *WidgetRenderer::GetRmlDocument() const
    {
        for (const auto &loaded : m_LoadedLayers)
        {
            if (loaded.document)
                return loaded.document;
        }
        return nullptr;
    }

    std::vector<Rml::ElementDocument *> WidgetRenderer::GetRmlDocuments() const
    {
        std::vector<Rml::ElementDocument *> docs;
        docs.reserve(m_LoadedLayers.size());
        for (const auto &loaded : m_LoadedLayers)
        {
            if (loaded.document)
                docs.push_back(loaded.document);
        }
        return docs;
    }

    void WidgetRenderer::SetPrimaryGameContext(bool isPrimary)
    {
        m_IsPrimaryGameContext = isPrimary;
        if (GameUISystem::IsRmlInitialized() && m_RmlContext && isPrimary)
        {
            GameUISystem::RegisterPrimaryContext(m_RmlContext);
        }
    }

    void WidgetRenderer::SetMousePosition(uint32_t mouseX, uint32_t mouseY)
    {
        m_MouseX = mouseX;
        m_MouseY = mouseY;
    }

    void WidgetRenderer::SetMouseHovered(bool hovered)
    {
        m_MouseHovered = hovered;
    }

    void WidgetRenderer::ProcessMouseWheel(float wheelX, float wheelY)
    {
        if (!GameUISystem::IsRmlInitialized() || !m_RmlContext)
            return;

        std::lock_guard<std::recursive_mutex> lock(GameUISystem::GetRmlMutex());
        m_RmlContext->ProcessMouseWheel(Rml::Vector2f(-wheelX, -wheelY), GetRmlModifiersFromInputSystem());
    }

    void WidgetRenderer::SetCanvasSize(uint32_t width, uint32_t height)
    {
        if (m_CanvasWidth != width || m_CanvasHeight != height)
        {
            m_CanvasWidth = width;
            m_CanvasHeight = height;
            const uint32_t cw = GetCanvasWidth();
            const uint32_t ch = GetCanvasHeight();
            for (const auto &layer : m_RenderLayers)
            {
                if (layer.widget)
                {
                    layer.widget->SetViewportSize(cw, ch);
                }
            }
        }
    }

    void WidgetRenderer::SetDpiScale(float dpiScale)
    {
        m_DpiScale = glm::clamp(dpiScale, 0.5f, 4.0f);
    }

    void WidgetRenderer::Resize(uint32_t width, uint32_t height)
    {
        m_Width = std::max(1u, width);
        m_Height = std::max(1u, height);
        m_Projection = glm::ortho(0.0f, static_cast<float>(m_Width), static_cast<float>(m_Height), 0.0f);
        m_RmlProjection = m_Projection;
        if (m_CanvasWidth == 0 || m_CanvasHeight == 0)
        {
            for (const auto &layer : m_RenderLayers)
            {
                if (layer.widget)
                {
                    layer.widget->SetViewportSize(m_Width, m_Height);
                }
            }
        }
    }

    void WidgetRenderer::BuildRenderLayers()
    {
        m_RenderLayers.clear();
        if (!m_ActiveWidget)
            return;

        std::unordered_set<uint64_t> visited;
        std::function<void(const Ref<WidgetCanvas> &, bool)> collectWidget = [&](const Ref<WidgetCanvas> &widget, bool blocksLower)
        {
            if (!widget)
                return;

            const uint64_t widgetHandle = static_cast<uint64_t>(widget->handle);
            if (widgetHandle != 0 && visited.contains(widgetHandle))
                return;
            if (widgetHandle != 0)
                visited.insert(widgetHandle);

            m_RenderLayers.push_back({ widget, blocksLower || widget->BlocksWidgetsBelow() });

            AssetManager *assetManager = AssetManager::GetInstance();
            for (const WidgetChildEntry &child : widget->GetChildWidgets())
            {
                if (!child.enabled || child.handle == AssetHandle(0) || !assetManager)
                    continue;

                Ref<WidgetCanvas> childWidget = assetManager->GetAsset<WidgetCanvas>(child.handle);
                if (!childWidget)
                    continue;

                collectWidget(childWidget, child.blockWidgetsBelow);
            }
        };

        collectWidget(m_ActiveWidget, m_ActiveWidget->BlocksWidgetsBelow());
    }

    void WidgetRenderer::Update(float deltaTime)
    {
        (void)deltaTime;
        BuildRenderLayers();

        if (!GameUISystem::IsRmlInitialized())
            return;

        const bool allowPointerInteraction = (InputSystem::GetCursorMode() != CursorMode::Disabled);
        const uint32_t canvasW = GetCanvasWidth();
        const uint32_t canvasH = GetCanvasHeight();

        std::vector<Ref<WidgetCanvas>> rmlLayers;
        rmlLayers.reserve(m_RenderLayers.size());
        for (const WidgetRenderLayer &layer : m_RenderLayers)
        {
            if (layer.widget && layer.widget->IsEnabled() && layer.widget->HasRmlDocument())
            {
                layer.widget->SetViewportSize(canvasW, canvasH);
                rmlLayers.push_back(layer.widget);
            }
        }

        std::lock_guard<std::recursive_mutex> lock(GameUISystem::GetRmlMutex());

        if (rmlLayers.empty())
        {
            if (!m_LoadedLayers.empty())
            {
                CloseLoadedLayers();
            }
            return;
        }

        if (!m_RmlContext)
        {
            m_RmlContext = Rml::CreateContext(m_RmlContextName, Rml::Vector2i(static_cast<int>(canvasW), static_cast<int>(canvasH)));
            if (m_RmlContext && m_IsPrimaryGameContext)
            {
                GameUISystem::RegisterPrimaryContext(m_RmlContext);
            }
        }

        if (!m_RmlContext)
            return;

        const Ref<WidgetCanvas> &rootCanvas = m_ActiveWidget ? m_ActiveWidget : rmlLayers.front();

        uint32_t rmlCtxW = canvasW;
        uint32_t rmlCtxH = canvasH;
        float dpRatio = m_DpiScale;
        const float rmlMouseX = static_cast<float>(m_MouseX);
        const float rmlMouseY = static_cast<float>(m_MouseY);

        if (m_CanvasWidth > 0 && m_CanvasHeight > 0)
        {
            m_RmlProjection = m_Projection;
            dpRatio = m_DpiScale;
        }
        else
        {
            const glm::uvec2 &refRes = rootCanvas->GetReferenceResolution();
            const uint32_t vpW = std::max(1u, m_Width);
            const uint32_t vpH = std::max(1u, m_Height);

            // Always render RmlUi at 1:1 physical viewport resolution and scale layout via dpRatio
            // so text glyphs and borders remain razor sharp at any dock size or monitor DPI.
            rmlCtxW = vpW;
            rmlCtxH = vpH;
            m_RmlProjection = m_Projection;
            dpRatio = ComputeEffectiveDpRatio(
                rootCanvas->GetScaleMode(),
                vpW,
                vpH,
                refRes.x,
                refRes.y,
                m_DpiScale,
                rootCanvas->GetMatchWidthOrHeight(),
                rootCanvas->GetMinUiScale(),
                rootCanvas->GetMaxUiScale());
        }

        const Rml::Vector2i targetDims(static_cast<int>(rmlCtxW), static_cast<int>(rmlCtxH));
        if (m_RmlContext->GetDimensions() != targetDims)
        {
            m_RmlContext->SetDimensions(targetDims);
        }
        m_RmlContext->SetDensityIndependentPixelRatio(dpRatio);

        const uint64_t hotReloadGen = GameUISystem::GetHotReloadGeneration();
        const bool hotReloaded = (hotReloadGen != m_LoadedHotReloadGen);

        bool needsReload = hotReloaded || (m_LoadedLayers.size() != rmlLayers.size());
        if (!needsReload)
        {
            for (size_t i = 0; i < rmlLayers.size(); ++i)
            {
                const LoadedRmlLayer &loaded = m_LoadedLayers[i];
                if (loaded.canvas.lock().get() != rmlLayers[i].get()
                    || loaded.revision != rmlLayers[i]->GetRmlRevision()
                    || !loaded.document)
                {
                    needsReload = true;
                    break;
                }
            }
        }

        if (needsReload)
        {
            if (hotReloaded)
            {
                Rml::Factory::ClearStyleSheetCache();
                Rml::Factory::ClearTemplateCache();
            }

            CloseLoadedLayers();

            for (const Ref<WidgetCanvas> &layerCanvas : rmlLayers)
            {
                Rml::ElementDocument *doc = nullptr;
                const std::string &inlineSource = layerCanvas->GetRmlSource();
                const std::string &inlineRcss = layerCanvas->GetRmlStyleSheet();
                const std::string &docPath = layerCanvas->GetRmlDocumentPath();

                if (!inlineSource.empty())
                {
                    std::string fullDoc = inlineSource;
                    if (!inlineRcss.empty())
                    {
                        const std::string styleTag = "<style>\n" + inlineRcss + "\n</style>\n";
                        const size_t headClose = fullDoc.find("</head>");
                        if (headClose != std::string::npos)
                        {
                            fullDoc.insert(headClose, styleTag);
                        }
                        else if (fullDoc.find("<rml") == std::string::npos)
                        {
                            fullDoc = "<rml>\n<head>\n" + styleTag + "</head>\n<body>\n" + fullDoc + "\n</body>\n</rml>";
                        }
                        else if (const size_t bodyOpen = fullDoc.find("<body"); bodyOpen != std::string::npos)
                        {
                            fullDoc.insert(bodyOpen, "<head>\n" + styleTag + "</head>\n");
                        }
                    }
                    else if (fullDoc.find("<rml") == std::string::npos)
                    {
                        fullDoc = "<rml>\n<head></head>\n<body>\n" + fullDoc + "\n</body>\n</rml>";
                    }

                    doc = m_RmlContext->LoadDocumentFromMemory(fullDoc, RmlUiFileInterface::SanitizeDocumentUrl(docPath));
                }
                else if (!docPath.empty())
                {
                    GameUISystem::WatchFile(docPath);
                    if (IsHtmlFilePath(docPath))
                    {
                        const std::filesystem::path resolved = RmlUiFileInterface::ResolvePath(docPath);
                        std::ifstream ifs(resolved, std::ios::binary);
                        if (ifs.is_open())
                        {
                            std::ostringstream oss;
                            oss << ifs.rdbuf();
                            const std::string normalized = NormalizeHtmlToRmlImpl(oss.str());
                            doc = m_RmlContext->LoadDocumentFromMemory(normalized, RmlUiFileInterface::SanitizeDocumentUrl(resolved.generic_string()));
                        }
                    }
                    else
                    {
                        doc = m_RmlContext->LoadDocument(RmlUiFileInterface::SanitizeDocumentUrl(docPath));
                    }
                }

                if (doc)
                {
                    ApplyDefaultUaStyleSheet(doc);
                    layerCanvas->AttachRmlDocument(doc);
                    doc->Show();
                }

                m_LoadedLayers.push_back({ layerCanvas, doc, layerCanvas->GetRmlRevision() });
            }

            m_LoadedHotReloadGen = hotReloadGen;
        }

        const uint32_t vpW = std::max(1u, m_Width);
        const uint32_t vpH = std::max(1u, m_Height);
        const bool pointerHovered = allowPointerInteraction && m_MouseHovered;

        if (m_IsPrimaryGameContext)
        {
            GameUISystem::UpdatePrimaryPointerTransform(
                vpW,
                vpH,
                rmlCtxW,
                rmlCtxH,
                pointerHovered,
                rmlMouseX,
                rmlMouseY);
        }

        const int rmlMods = GetRmlModifiersFromInputSystem();
        if (pointerHovered)
        {
            m_RmlContext->ProcessMouseMove(static_cast<int>(rmlMouseX), static_cast<int>(rmlMouseY), rmlMods);
        }
        else if (m_PrevMouseHovered)
        {
            m_RmlContext->ProcessMouseLeave();
        }
        m_PrevMouseHovered = pointerHovered;

        if (!m_IsPrimaryGameContext && m_PreviewInteractionEnabled)
        {
            const MouseCode mouseCodes[3] = { Mouse::ButtonLeft, Mouse::ButtonRight, Mouse::ButtonMiddle };
            for (int btnIdx = 0; btnIdx < 3; ++btnIdx)
            {
                const bool down = pointerHovered && InputSystem::IsMouseButtonPressed(mouseCodes[btnIdx]);
                if (down != m_PrevMouseButtons[btnIdx])
                {
                    if (down)
                        m_RmlContext->ProcessMouseButtonDown(btnIdx, rmlMods);
                    else
                        m_RmlContext->ProcessMouseButtonUp(btnIdx, rmlMods);
                    m_PrevMouseButtons[btnIdx] = down;
                }
            }
        }

        m_RmlContext->Update();
    }

    void WidgetRenderer::Render(nri::CommandBuffer *cmd, RenderTarget *fb, Texture *sceneBackdropTex, Texture *sceneBackdropBlurredTex)
    {
        if (!cmd || !fb || !GameUISystem::IsRmlInitialized() || !m_RmlContext)
            return;

        if (!GetRmlDocument() && !(m_IsPrimaryGameContext && GameUISystem::IsDebuggerVisible()))
            return;

        std::lock_guard<std::recursive_mutex> lock(GameUISystem::GetRmlMutex());
        if (RmlUiRenderInterface *rmlRenderer = GameUISystem::GetRenderInterface())
        {
            rmlRenderer->SetSceneBackdropTextures(sceneBackdropTex, sceneBackdropBlurredTex);
            rmlRenderer->BeginFrame(cmd, fb, m_RmlProjection, m_View);
            m_RmlContext->Render();
            rmlRenderer->EndFrame();
        }
    }

    Ref<WidgetRenderer> WidgetRenderer::Create(uint32_t width, uint32_t height)
    {
        return CreateRef<WidgetRenderer>(width, height);
    }
}
