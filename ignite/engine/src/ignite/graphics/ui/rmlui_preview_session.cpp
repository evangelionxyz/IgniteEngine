// Copyright (c) 2026 Evangelion Manuhutu

#include "ignite_pch.hpp"

#include "rmlui_preview_session.hpp"

#include "ignite/core/device/device_manager.hpp"
#include "ignite/graphics/bindless_system.hpp"
#include "ignite/graphics/gpu_upload_sync.hpp"
#include "ignite/graphics/render_target.hpp"
#include "ignite/graphics/texture.hpp"
#include "ignite/graphics/ui/game_ui_system.hpp"
#include "ignite/graphics/ui/rmlui_nri_backend.hpp"
#include "ignite/graphics/ui/ui_data_model.hpp"
#include "ignite/graphics/ui/widget_renderer.hpp"

#include <RmlUi/Core/Box.h>
#include <RmlUi/Core/Context.h>
#include <RmlUi/Core/Core.h>
#include <RmlUi/Core/Element.h>
#include <RmlUi/Core/ElementDocument.h>
#include <RmlUi/Core/Factory.h>
#include <RmlUi/Core/PropertyIdSet.h>

#include <nlohmann/json.hpp>

#include <algorithm>
#include <filesystem>
#include <regex>

namespace ignite
{
    namespace
    {
        static glm::vec4 BackdropClearColor(int backdrop)
        {
            switch (backdrop)
            {
            case 1:  return glm::vec4(0.118f, 0.133f, 0.169f, 1.0f); // Slate #1e222b
            case 2:  return glm::vec4(0.925f, 0.937f, 0.957f, 1.0f); // Light #eceff4
            case 3:  return glm::vec4(0.227f, 0.247f, 0.294f, 1.0f); // Mid #3a3f4b
            case 0:
            default: return glm::vec4(0.067f, 0.075f, 0.094f, 1.0f); // Dark #111318
            }
        }

        static nlohmann::json SerializeDomNode(Rml::Element *el, int depth, int &nodeCount)
        {
            constexpr int kMaxDepth = 16;
            constexpr int kMaxNodes = 512;
            if (!el || depth > kMaxDepth || nodeCount >= kMaxNodes)
                return nullptr;

            ++nodeCount;
            const Rml::Vector2f pos = el->GetAbsoluteOffset(Rml::BoxArea::Border);
            const Rml::Vector2f sz = el->GetBox().GetSize(Rml::BoxArea::Border);
            nlohmann::json node = {
                { "tag", el->GetTagName() },
                { "id", el->GetId() },
                { "classes", el->GetClassNames() },
                { "bounds", { pos.x, pos.y, sz.x, sz.y } },
                { "visible", el->IsVisible() }
            };

            nlohmann::json children = nlohmann::json::array();
            const int childCount = el->GetNumChildren();
            for (int i = 0; i < childCount && nodeCount < kMaxNodes; ++i)
            {
                Rml::Element *child = el->GetChild(i);
                if (!child || child->GetTagName() == "#text")
                    continue;
                nlohmann::json cJson = SerializeDomNode(child, depth + 1, nodeCount);
                if (!cJson.is_null())
                    children.push_back(std::move(cJson));
            }
            if (!children.empty())
                node["children"] = std::move(children);
            return node;
        }
    }

    RmlUiPreviewSession::RmlUiPreviewSession()
    {
        m_Canvas = CreateRef<WidgetCanvas>();
        m_Canvas->SetName("UIStudioPreview");
        m_MockDataModels = std::make_unique<UIDataModelManager>();
        SyncCanvasSettings();
    }

    RmlUiPreviewSession::~RmlUiPreviewSession()
    {
        DestroyCommandResources();
        if (m_MockDataModels && m_Renderer && m_Renderer->GetRmlContext())
            m_MockDataModels->UnbindContext(m_Renderer->GetRmlContext());
        m_MockDataModels.reset();
        m_Renderer.reset();
        m_Canvas.reset();
        m_FallbackRT.reset();
    }

    void RmlUiPreviewSession::EnsureCommandResources()
    {
        auto *dm = DeviceManager::GetInstance();
        if (!dm || !dm->GetDevice() || !dm->GetGraphicsQueue())
            return;

        const auto &nri = dm->GetCoreInterface();
        nri::Device *device = dm->GetDevice();
        if (!m_CmdFence)
        {
            nri::FenceDesc fd = {};
            fd.initialValue = 0;
            if (nri.CreateFence(*device, fd, m_CmdFence) != nri::Result::SUCCESS)
                m_CmdFence = nullptr;
        }
        for (auto &slot : m_CmdSlots)
        {
            if (!slot.allocator)
            {
                if (nri.CreateCommandAllocator(*dm->GetGraphicsQueue(), slot.allocator) == nri::Result::SUCCESS)
                    nri.CreateCommandBuffer(*slot.allocator, slot.cmd);
            }
        }
    }

    void RmlUiPreviewSession::DestroyCommandResources()
    {
        auto *dm = DeviceManager::GetInstance();
        if (!dm || !dm->GetDevice())
            return;

        const auto &nri = dm->GetCoreInterface();
        if (m_CmdFence && m_NextFenceValue > 1)
        {
            const uint64_t last = m_NextFenceValue - 1;
            if (nri.GetFenceValue(*m_CmdFence) < last)
                nri.Wait(*m_CmdFence, last);
        }
        for (auto &slot : m_CmdSlots)
        {
            if (slot.cmd) { nri.DestroyCommandBuffer(slot.cmd); slot.cmd = nullptr; }
            if (slot.allocator) { nri.DestroyCommandAllocator(slot.allocator); slot.allocator = nullptr; }
            slot.fenceValue = 0;
        }
        if (m_CmdFence)
        {
            nri.DestroyFence(m_CmdFence);
            m_CmdFence = nullptr;
        }
    }

    void RmlUiPreviewSession::Render(RenderTarget *outputRT)
    {
        if (!outputRT)
            return;

        auto *dm = DeviceManager::GetInstance();
        if (!dm || !dm->GetDevice() || !dm->GetGraphicsQueue())
            return;

        EnsureCommandResources();
        CmdSlot &slot = m_CmdSlots[m_ActiveCmdSlot];
        if (!slot.allocator || !slot.cmd)
            return;

        const auto &nri = dm->GetCoreInterface();
        if (m_CmdFence && slot.fenceValue > 0 && nri.GetFenceValue(*m_CmdFence) < slot.fenceValue)
        {
            nri.Wait(*m_CmdFence, slot.fenceValue);
        }

        nri.ResetCommandAllocator(*slot.allocator);
        if (nri.BeginCommandBuffer(*slot.cmd, BindlessSystem::GetDescriptorPool()) != nri::Result::SUCCESS)
            return;

        Render(slot.cmd, outputRT);
        nri.EndCommandBuffer(*slot.cmd);

        const uint64_t sigVal = m_NextFenceValue;
        nri::FenceSubmitDesc signalFence = {};
        signalFence.fence = m_CmdFence;
        signalFence.value = sigVal;
        signalFence.stages = nri::StageBits::ALL;

        nri::QueueSubmitDesc submitDesc = {};
        submitDesc.commandBuffers = &slot.cmd;
        submitDesc.commandBufferNum = 1;
        if (m_CmdFence)
        {
            submitDesc.signalFences = &signalFence;
            submitDesc.signalFenceNum = 1;
        }

        {
            std::lock_guard<std::mutex> lock(GPUUploadSync::GetQueueMutex());
            if (nri.QueueSubmit(*dm->GetGraphicsQueue(), submitDesc) == nri::Result::SUCCESS)
            {
                slot.fenceValue = sigVal;
                ++m_NextFenceValue;
            }
        }
        m_ActiveCmdSlot = (m_ActiveCmdSlot + 1) % kCmdSlots;
    }

    void RmlUiPreviewSession::EnsureInitialized()
    {
        const uint32_t w = std::max(64u, m_Settings.width);
        const uint32_t h = std::max(64u, m_Settings.height);
        if (!m_Renderer)
        {
            m_Renderer = WidgetRenderer::Create(w, h);
            m_Renderer->SetPrimaryGameContext(false);
            m_Renderer->SetPreviewInteractionEnabled(false); // Studio injects clicks directly.
            m_Renderer->SetActiveWidget(m_Canvas);
        }
        else if (m_Renderer->GetWidth() != w || m_Renderer->GetHeight() != h)
        {
            m_Renderer->Resize(w, h);
        }
        m_Renderer->SetDpiScale(m_Settings.dpiScale);
    }

    void RmlUiPreviewSession::SyncCanvasSettings()
    {
        if (!m_Canvas)
            return;
        m_Canvas->SetScaleMode(m_Settings.scaleMode);
        m_Canvas->SetReferenceResolution({ std::max(1u, m_Settings.refWidth), std::max(1u, m_Settings.refHeight) });
        m_Canvas->SetMatchWidthOrHeight(m_Settings.matchWidthOrHeight);
        m_Canvas->SetMinUiScale(m_Settings.minUiScale);
        m_Canvas->SetMaxUiScale(m_Settings.maxUiScale);
    }

    std::string RmlUiPreviewSession::BuildMergedRml(
        const std::string &rmlSource,
        const std::string &rcssSource,
        const std::string &docPath) const
    {
        std::string full = WidgetRenderer::NormalizeHtmlToRml(rmlSource);
        if (full.empty())
        {
            full = "<rml><head></head><body><div style=\"padding:24dp;color:#9aa3b2;\">No RML/HTML document active.</div></body></rml>";
        }

        if (!rcssSource.empty())
        {
            // Strip stylesheet <link> tags when live in-memory RCSS overrides them,
            // preventing stale on-disk styles from conflicting with unsaved edits.
            static const std::regex kLinkStylesheetRegex(R"(<link[^>]*type\s*=\s*["']text/rcss["'][^>]*/?>)", std::regex::icase);
            full = std::regex_replace(full, kLinkStylesheetRegex, "");

            const std::string styleTag = "<style>\n" + rcssSource + "\n</style>\n";
            const size_t headClose = full.find("</head>");
            if (headClose != std::string::npos)
            {
                full.insert(headClose, styleTag);
            }
            else if (full.find("<rml") == std::string::npos)
            {
                full = "<rml>\n<head>\n" + styleTag + "</head>\n<body>\n" + full + "\n</body>\n</rml>";
            }
            else if (const size_t bodyOpen = full.find("<body"); bodyOpen != std::string::npos)
            {
                full.insert(bodyOpen, "<head>\n" + styleTag + "</head>\n");
            }
        }
        else if (full.find("<rml") == std::string::npos)
        {
            full = "<rml>\n<head></head>\n<body>\n" + full + "\n</body>\n</rml>";
        }

        (void)docPath;
        return full;
    }

    void RmlUiPreviewSession::SetSources(
        const std::string &rmlSource,
        const std::string &rcssSource,
        const std::string &baseDir,
        const std::string &docPath)
    {
        m_RawRml = rmlSource;
        m_RawRcss = rcssSource;
        m_BaseDir = baseDir;
        m_DocPath = docPath;

        EnsureInitialized();
        SyncCanvasSettings();

        const std::string merged = BuildMergedRml(rmlSource, rcssSource, docPath);
        std::string virtualPath = docPath;
        if (virtualPath.empty() && !baseDir.empty())
            virtualPath = (std::filesystem::path(baseDir) / "studio_preview.rml").generic_string();
        if (virtualPath.empty())
            virtualPath = "studio_preview.rml";

        const uint64_t beforeDiagId = RmlUiSystemInterface::GetLatestDiagnosticId();

        if (GameUISystem::IsRmlInitialized())
        {
            std::lock_guard<std::recursive_mutex> lock(GameUISystem::GetRmlMutex());
            Rml::Factory::ClearStyleSheetCache();
            Rml::Factory::ClearTemplateCache();
        }

        m_Canvas->SetRmlDocumentPath(RmlUiFileInterface::SanitizeDocumentUrl(virtualPath));
        m_Canvas->SetRmlSource(merged);
        m_Canvas->SetRmlStyleSheet(""); // Already merged in-order into <head>
        m_Canvas->MarkRmlDirty();
        m_NeedsReload = false;

        m_Renderer->SetActiveWidget(m_Canvas);
        m_Renderer->Update(0.0f);

        m_LastDiagnostics = RmlUiSystemInterface::GetDiagnostics(beforeDiagId);
    }

    void RmlUiPreviewSession::ApplySettingsJson(const std::string &jsonStr)
    {
        if (jsonStr.empty())
            return;

        try
        {
            const auto j = nlohmann::json::parse(jsonStr);
            if (j.contains("width")) m_Settings.width = std::clamp(j["width"].get<uint32_t>(), 64u, 4096u);
            if (j.contains("height")) m_Settings.height = std::clamp(j["height"].get<uint32_t>(), 64u, 4096u);
            if (j.contains("dpiScale")) m_Settings.dpiScale = std::clamp(j["dpiScale"].get<float>(), 0.5f, 4.0f);
            if (j.contains("scaleMode")) m_Settings.scaleMode = static_cast<WidgetScaleMode>(std::clamp(j["scaleMode"].get<int>(), 0, 2));
            if (j.contains("refWidth")) m_Settings.refWidth = std::max(1u, j["refWidth"].get<uint32_t>());
            if (j.contains("refHeight")) m_Settings.refHeight = std::max(1u, j["refHeight"].get<uint32_t>());
            if (j.contains("matchWidthOrHeight")) m_Settings.matchWidthOrHeight = std::clamp(j["matchWidthOrHeight"].get<float>(), 0.0f, 1.0f);
            if (j.contains("minUiScale")) m_Settings.minUiScale = std::clamp(j["minUiScale"].get<float>(), 0.25f, 4.0f);
            if (j.contains("maxUiScale")) m_Settings.maxUiScale = std::clamp(j["maxUiScale"].get<float>(), m_Settings.minUiScale, 4.0f);
            if (j.contains("backdrop")) m_Settings.backdrop = std::clamp(j["backdrop"].get<int>(), 0, 5);
            if (j.contains("debuggerVisible"))
            {
                const bool wantDbg = j["debuggerVisible"].get<bool>();
                m_Settings.debuggerVisible = wantDbg;
                EnsureInitialized();
                if (Rml::Context *ctx = m_Renderer ? m_Renderer->GetRmlContext() : nullptr)
                {
                    GameUISystem::SetDebuggerContext(ctx);
                    GameUISystem::SetDebuggerVisible(wantDbg);
                }
            }

            SyncCanvasSettings();
            if (m_Renderer)
            {
                m_Renderer->Resize(m_Settings.width, m_Settings.height);
                m_Renderer->SetDpiScale(m_Settings.dpiScale);
            }
        }
        catch (...)
        {
        }
    }

    void RmlUiPreviewSession::Update(float deltaTime)
    {
        EnsureInitialized();
        if (m_NeedsReload)
        {
            SetSources(m_RawRml, m_RawRcss, m_BaseDir, m_DocPath);
            return;
        }
        m_Renderer->SetMouseHovered(m_MouseHovered);
        m_Renderer->SetMousePosition(
            static_cast<uint32_t>(std::max(0.0f, m_MouseX)),
            static_cast<uint32_t>(std::max(0.0f, m_MouseY)));
        m_Renderer->Update(deltaTime);
    }

    void RmlUiPreviewSession::Render(nri::CommandBuffer *cmd, RenderTarget *outputRT)
    {
        if (!cmd || !outputRT)
            return;

        EnsureInitialized();
        const uint32_t w = std::max(1u, outputRT->GetWidth());
        const uint32_t h = std::max(1u, outputRT->GetHeight());
        if (m_Renderer->GetWidth() != w || m_Renderer->GetHeight() != h)
        {
            m_Renderer->Resize(w, h);
        }

        Update(1.0f / 60.0f);

        RenderTarget *renderTarget = outputRT;
        const bool needsFallback = !outputRT->HasDepthAttachment();
        if (needsFallback)
        {
            if (!m_FallbackRT || m_FallbackRT->GetWidth() != w || m_FallbackRT->GetHeight() != h)
            {
                RenderTargetCreateInfo rtInfo = {};
                rtInfo.width = w;
                rtInfo.height = h;
                rtInfo.attachments = {
                    FramebufferAttachments{ "[UIStudio Depth]", nri::Format::D32_SFLOAT_S8_UINT, nri::Layout::DEPTH_STENCIL_ATTACHMENT },
                    FramebufferAttachments{ "[UIStudio Color]", nri::Format::RGBA8_UNORM, nri::Layout::COLOR_ATTACHMENT },
                };
                m_FallbackRT = RenderTarget::Create(rtInfo, "[UIStudio Fallback RT]");
            }
            if (m_FallbackRT)
                renderTarget = m_FallbackRT.get();
        }

        const glm::vec4 clearCol = BackdropClearColor(m_Settings.backdrop);
        renderTarget->SetClearColorAttachmentFloat(clearCol, 0);
        if (renderTarget->HasDepthAttachment())
            renderTarget->SetClearDepthAttachment(1.0f, 0);
        renderTarget->BeginRendering(cmd, true, renderTarget->HasDepthAttachment());
        renderTarget->EndRendering(cmd);

        if (m_Settings.backdrop == 5 && m_LiveSceneBackdropTex)
            m_Renderer->Render(cmd, renderTarget, m_LiveSceneBackdropTex, nullptr);
        else
            m_Renderer->Render(cmd, renderTarget);

        if (needsFallback && renderTarget == m_FallbackRT.get())
        {
            auto srcTex = m_FallbackRT->GetColorAttachment(0);
            auto dstTex = outputRT->GetColorAttachment(0);
            auto *dm = DeviceManager::GetInstance();
            if (srcTex && dstTex && srcTex->GetHandle() && dstTex->GetHandle() && dm)
            {
                const auto &nri = dm->GetCoreInterface();
                nri::TextureBarrierDesc barriers[2] = {};
                barriers[0].texture = srcTex->GetHandle();
                barriers[0].before = { srcTex->GetCurrentAccess(), srcTex->GetCurrentLayout(), srcTex->GetCurrentStages() };
                barriers[0].after = { nri::AccessBits::COPY_SOURCE, nri::Layout::COPY_SOURCE, nri::StageBits::COPY };
                barriers[0].mipNum = 1; barriers[0].layerNum = 1; barriers[0].planes = nri::PlaneBits::ALL;

                barriers[1].texture = dstTex->GetHandle();
                barriers[1].before = { dstTex->GetCurrentAccess(), dstTex->GetCurrentLayout(), dstTex->GetCurrentStages() };
                barriers[1].after = { nri::AccessBits::COPY_DESTINATION, nri::Layout::COPY_DESTINATION, nri::StageBits::COPY };
                barriers[1].mipNum = 1; barriers[1].layerNum = 1; barriers[1].planes = nri::PlaneBits::ALL;

                nri::BarrierDesc bd = {};
                bd.textures = barriers;
                bd.textureNum = 2;
                nri.CmdBarrier(*cmd, bd);

                nri::TextureRegionDesc region = {};
                region.width = static_cast<nri::Dim_t>(std::min(srcTex->GetWidth(), dstTex->GetWidth()));
                region.height = static_cast<nri::Dim_t>(std::min(srcTex->GetHeight(), dstTex->GetHeight()));
                region.depth = 1;
                nri.CmdCopyTexture(*cmd, *dstTex->GetHandle(), &region, *srcTex->GetHandle(), &region);

                srcTex->SetCurrentState(nri::Layout::COPY_SOURCE, nri::AccessBits::COPY_SOURCE, nri::StageBits::COPY);
                dstTex->SetCurrentState(nri::Layout::COPY_DESTINATION, nri::AccessBits::COPY_DESTINATION, nri::StageBits::COPY);
            }
        }
    }

    void RmlUiPreviewSession::InjectMouseMove(float x, float y, bool hovered)
    {
        m_MouseX = x;
        m_MouseY = y;
        m_MouseHovered = hovered;
        if (!m_Renderer || !m_Renderer->GetRmlContext() || !GameUISystem::IsRmlInitialized())
            return;
        std::lock_guard<std::recursive_mutex> lock(GameUISystem::GetRmlMutex());
        if (hovered)
            m_Renderer->GetRmlContext()->ProcessMouseMove(static_cast<int>(x), static_cast<int>(y), 0);
        else
            m_Renderer->GetRmlContext()->ProcessMouseLeave();
    }

    bool RmlUiPreviewSession::InjectMouseButton(int rmlBtn, bool isDown, float x, float y)
    {
        m_MouseX = x;
        m_MouseY = y;
        m_MouseHovered = true;
        if (!m_Renderer || !m_Renderer->GetRmlContext() || !GameUISystem::IsRmlInitialized())
            return false;
        std::lock_guard<std::recursive_mutex> lock(GameUISystem::GetRmlMutex());
        auto *ctx = m_Renderer->GetRmlContext();
        ctx->ProcessMouseMove(static_cast<int>(x), static_cast<int>(y), 0);
        const bool propagated = isDown
            ? ctx->ProcessMouseButtonDown(rmlBtn, 0)
            : ctx->ProcessMouseButtonUp(rmlBtn, 0);
        ctx->Update();
        return !propagated;
    }

    bool RmlUiPreviewSession::InjectMouseWheel(float dx, float dy)
    {
        if (!m_Renderer || !m_Renderer->GetRmlContext() || !GameUISystem::IsRmlInitialized())
            return false;
        std::lock_guard<std::recursive_mutex> lock(GameUISystem::GetRmlMutex());
        return !m_Renderer->GetRmlContext()->ProcessMouseWheel(Rml::Vector2f(-dx, -dy), 0);
    }

    std::string RmlUiPreviewSession::PickElementJson(float x, float y)
    {
        nlohmann::json out = { { "found", false } };
        if (!m_Renderer || !m_Renderer->GetRmlContext() || !GameUISystem::IsRmlInitialized())
            return out.dump();

        std::lock_guard<std::recursive_mutex> lock(GameUISystem::GetRmlMutex());
        Rml::Context *ctx = m_Renderer->GetRmlContext();
        ctx->ProcessMouseMove(static_cast<int>(x), static_cast<int>(y), 0);
        ctx->Update();

        Rml::Element *el = ctx->GetHoverElement();
        if (!el)
            return out.dump();

        const Rml::Vector2f pos = el->GetAbsoluteOffset(Rml::BoxArea::Border);
        const Rml::Vector2f sz = el->GetBox().GetSize(Rml::BoxArea::Border);

        auto propStr = [el](Rml::PropertyId pid) -> std::string
        {
            if (const Rml::Property *p = el->GetProperty(pid))
                return p->ToString();
            return "";
        };

        out["found"] = true;
        out["tag"] = el->GetTagName();
        out["id"] = el->GetId();
        out["classes"] = el->GetClassNames();
        out["bounds"] = { pos.x, pos.y, sz.x, sz.y };
        out["styles"] = {
            { "display", propStr(Rml::PropertyId::Display) },
            { "position", propStr(Rml::PropertyId::Position) },
            { "width", propStr(Rml::PropertyId::Width) },
            { "height", propStr(Rml::PropertyId::Height) },
            { "fontSize", propStr(Rml::PropertyId::FontSize) },
            { "color", propStr(Rml::PropertyId::Color) },
            { "backgroundColor", propStr(Rml::PropertyId::BackgroundColor) },
            { "padding", propStr(Rml::PropertyId::PaddingTop) + " " + propStr(Rml::PropertyId::PaddingRight) + " " + propStr(Rml::PropertyId::PaddingBottom) + " " + propStr(Rml::PropertyId::PaddingLeft) },
            { "margin", propStr(Rml::PropertyId::MarginTop) + " " + propStr(Rml::PropertyId::MarginRight) + " " + propStr(Rml::PropertyId::MarginBottom) + " " + propStr(Rml::PropertyId::MarginLeft) },
            { "pointerEvents", propStr(Rml::PropertyId::PointerEvents) }
        };
        return out.dump();
    }

    std::string RmlUiPreviewSession::GetDomTreeJson() const
    {
        nlohmann::json arr = nlohmann::json::array();
        if (!m_Renderer || !GameUISystem::IsRmlInitialized())
            return arr.dump();

        std::lock_guard<std::recursive_mutex> lock(GameUISystem::GetRmlMutex());
        int nodeCount = 0;
        for (Rml::ElementDocument *doc : m_Renderer->GetRmlDocuments())
        {
            nlohmann::json n = SerializeDomNode(doc, 0, nodeCount);
            if (!n.is_null())
                arr.push_back(std::move(n));
        }
        return arr.dump();
    }

    std::string RmlUiPreviewSession::GetDiagnosticsJson() const
    {
        nlohmann::json arr = nlohmann::json::array();
        for (const RmlUiDiagnostic &d : m_LastDiagnostics)
        {
            arr.push_back({
                { "id", d.id },
                { "level", d.level },
                { "message", d.message },
                { "file", d.file },
                { "line", d.line }
            });
        }
        return arr.dump();
    }

    void RmlUiPreviewSession::ClearDiagnostics()
    {
        m_LastDiagnostics.clear();
        RmlUiSystemInterface::ClearDiagnostics();
    }

    std::string RmlUiPreviewSession::GetMockBindingsJson() const
    {
        nlohmann::json arr = nlohmann::json::array();
        if (m_RawRml.empty())
            return arr.dump();

        std::string activeModel = "hud";
        static const std::regex kModelRegex(R"(data-model\s*=\s*["']([A-Za-z0-9_]+)["'])");
        std::smatch mMatch;
        if (std::regex_search(m_RawRml, mMatch, kModelRegex) && mMatch.size() > 1)
            activeModel = mMatch[1].str();

        std::unordered_set<std::string> seen;
        auto pushVar = [&](const std::string &rawKey)
        {
            std::string key = rawKey;
            key.erase(std::remove_if(key.begin(), key.end(), [](unsigned char ch) { return std::isspace(ch); }), key.end());
            if (key.empty() || !seen.insert(key).second)
                return;
            std::string model = activeModel;
            std::string field = key;
            const size_t dot = key.find('.');
            if (dot != std::string::npos)
            {
                model = key.substr(0, dot);
                field = key.substr(dot + 1);
            }
            std::string kind = "string";
            nlohmann::json val = "";
            if (m_MockDataModels)
            {
                Rml::Variant v;
                if (m_MockDataModels->GetVariant(model, field, v))
                {
                    if (v.GetType() == Rml::Variant::BOOL) { kind = "bool"; val = v.Get<bool>(); }
                    else if (v.GetType() == Rml::Variant::DOUBLE || v.GetType() == Rml::Variant::FLOAT || v.GetType() == Rml::Variant::INT || v.GetType() == Rml::Variant::INT64) { kind = "float"; val = v.Get<double>(); }
                    else { kind = "string"; val = v.Get<Rml::String>(); }
                }
            }
            arr.push_back({ { "model", model }, { "key", field }, { "kind", kind }, { "value", val } });
        };

        static const std::regex kMustacheRegex(R"(\{\{\s*([A-Za-z0-9_\.]+)\s*\}\})");
        for (std::sregex_iterator it(m_RawRml.begin(), m_RawRml.end(), kMustacheRegex), end; it != end; ++it)
            pushVar((*it)[1].str());

        static const std::regex kDataValRegex(R"(data-value\s*=\s*["']([A-Za-z0-9_\.]+)["'])");
        for (std::sregex_iterator it(m_RawRml.begin(), m_RawRml.end(), kDataValRegex), end; it != end; ++it)
            pushVar((*it)[1].str());

        return arr.dump();
    }

    void RmlUiPreviewSession::SetMockValueJson(const std::string &jsonStr)
    {
        if (jsonStr.empty())
            return;
        EnsureInitialized();
        if (!m_MockDataModels || !m_Renderer || !m_Renderer->GetRmlContext())
            return;

        try
        {
            const auto j = nlohmann::json::parse(jsonStr);
            const std::string model = j.value("model", std::string("hud"));
            const std::string key = j.value("key", std::string(""));
            const std::string type = j.value("type", std::string("string"));
            if (key.empty() || !j.contains("value"))
                return;

            std::lock_guard<std::recursive_mutex> lock(GameUISystem::GetRmlMutex());
            Rml::Context *ctx = m_Renderer->GetRmlContext();
            if (!m_MockDataModels->HasModel(model))
                m_MockDataModels->CreateModel(model, ctx);

            if (type == "bool")
                m_MockDataModels->SetBool(model, key, j["value"].get<bool>());
            else if (type == "float" || type == "number")
                m_MockDataModels->SetFloat(model, key, j["value"].get<double>());
            else if (type == "int")
                m_MockDataModels->SetInt(model, key, j["value"].get<int64_t>());
            else
                m_MockDataModels->SetString(model, key, j["value"].is_string() ? j["value"].get<std::string>() : j["value"].dump());

            m_Renderer->Update(0.0f);
        }
        catch (...)
        {
        }
    }
}
