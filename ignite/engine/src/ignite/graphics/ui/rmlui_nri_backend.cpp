// Copyright (c) 2026 Evangelion Manuhutu

#include "ignite_pch.hpp"

#include "rmlui_nri_backend.hpp"

#include "ignite/core/application.hpp"
#include "ignite/core/device/device_manager.hpp"
#include "ignite/core/log.hpp"
#include "ignite/graphics/bindless_system.hpp"
#include "ignite/graphics/binding_set.hpp"
#include "ignite/graphics/buffers/constant_buffer.hpp"
#include "ignite/graphics/buffers/index_buffer.hpp"
#include "ignite/graphics/buffers/vertex_buffer.hpp"
#include "ignite/graphics/graphics_pipeline.hpp"
#include "ignite/graphics/hash_keys.hpp"
#include "ignite/graphics/render_target.hpp"
#include "ignite/graphics/renderer.hpp"
#include "ignite/graphics/shader.hpp"
#include "ignite/graphics/texture.hpp"
#include "ignite/graphics/window.hpp"
#include "ignite/project/project.hpp"

#include <RmlUi/Core/Core.h>
#include <RmlUi/Core/Log.h>
#include <RmlUi_Platform_SDL.h>
#include <SDL3/SDL.h>
#include <stb_image.h>

#include <algorithm>
#include <cstdio>
#include <cstring>

namespace ignite
{
    namespace
    {
        struct RmlUiCameraBufferData
        {
            glm::mat4 projection;
            glm::mat4 view;
            glm::vec4 position;
        };

        static std::unordered_map<FramebufferKey, Ref<GraphicsPipeline>, FramebufferKeyHash> s_RmlUiPSOCache;
        static std::unordered_map<CameraBindingKey, Ref<BindingSet>, CameraBindingKeyHash> s_RmlUiBindingSetCache;

        static Ref<GraphicsPipeline> GetRmlUiPipelineForFB(RenderTarget *framebuffer)
        {
            const FramebufferKey key = MakeFramebufferKey(framebuffer);
            if (auto it = s_RmlUiPSOCache.find(key); it != s_RmlUiPSOCache.end())
            {
                return it->second;
            }

            GraphicsPipelineParams params;
            params.enableBlend = true;
            params.srcBlend = nri::BlendFactor::ONE;
            params.destBlend = nri::BlendFactor::ONE_MINUS_SRC_ALPHA;
            params.srcBlendAlpha = nri::BlendFactor::ONE;
            params.destBlendAlpha = nri::BlendFactor::ONE_MINUS_SRC_ALPHA;
            params.enableDepthWrite = false;
            params.enableDepthTest = false;
            params.enableDepthStencil = false;
            params.fillMode = nri::FillMode::SOLID;
            params.cullMode = nri::CullMode::NONE;
            params.depthFunc = nri::CompareOp::ALWAYS;

            BindingLayoutDesc bindingLayoutDesc;
            bindingLayoutDesc.SetVisibility(nri::StageBits::ALL);
            bindingLayoutDesc.AddItem(BindingLayoutItem::ConstantBuffer(0));
            bindingLayoutDesc.AddItem(BindingLayoutItem::Sampler(0));

            Ref<Shader> vertexShader = Shader::Create("resources/shaders/widget.vertex.hlsl", UMBRA_SHADER_TYPE_VERTEX, true);
            Ref<Shader> pixelShader = Shader::Create("resources/shaders/widget.pixel.hlsl", UMBRA_SHADER_TYPE_PIXEL, true);

            Ref<GraphicsPipeline> gp = GraphicsPipeline::Create("RmlUi Quad Pipeline");
            gp->SetShaders({ vertexShader, pixelShader })
                .AddBindingLayout(bindingLayoutDesc)
                .AddBindingLayout(BindlessSystem::GetBindingLayout())
                .Build(framebuffer, params);

            s_RmlUiPSOCache.emplace(key, gp);
            return gp;
        }

        static Ref<BindingSet> GetRmlUiBindingSet(nri::PipelineLayout *pipelineLayout, const Ref<ConstantBuffer> &cameraBuffer)
        {
            const CameraBindingKey key{ pipelineLayout, cameraBuffer ? cameraBuffer->GetDescriptor() : nullptr };
            if (auto it = s_RmlUiBindingSetCache.find(key); it != s_RmlUiBindingSetCache.end())
            {
                return it->second;
            }

            Ref<Texture> whiteTexture = Renderer::GetWhiteTexture();
            nri::Descriptor *sampler = whiteTexture ? whiteTexture->GetSampler() : nullptr;

            BindingSetDesc bindingSetDesc;
            bindingSetDesc.addItem(BindingSetItem::ConstantBuffer(0, cameraBuffer->GetDescriptor()));
            bindingSetDesc.addItem(BindingSetItem::Sampler(0, sampler));

            Ref<BindingSet> bindingSet = BindingSet::Create("[RmlUiRenderInterface] BindingSet", pipelineLayout, 0, bindingSetDesc);
            s_RmlUiBindingSetCache.emplace(key, bindingSet);
            return bindingSet;
        }
    }

    // -------------------------------------------------------------------------
    // RmlUiRenderInterface
    // -------------------------------------------------------------------------
    RmlUiRenderInterface::RmlUiRenderInterface()
    {
        m_CameraBuffer = ConstantBuffer::Create(sizeof(RmlUiCameraBufferData), false, 1, "[RmlUi] Camera Buffer");
        EnsureBuffers(4096, 8192);
    }

    RmlUiRenderInterface::~RmlUiRenderInterface()
    {
        m_Geometries.clear();
        m_Textures.clear();
    }

    void RmlUiRenderInterface::ClearCache()
    {
        s_RmlUiPSOCache.clear();
        s_RmlUiBindingSetCache.clear();
    }

    void RmlUiRenderInterface::EnsureBuffers(size_t vertexCount, size_t indexCount)
    {
        if (vertexCount > m_VertexBufferCapacity)
        {
            const size_t newCap = std::max(vertexCount, m_VertexBufferCapacity > 0 ? m_VertexBufferCapacity * 2 : size_t(4096));
            m_VertexBuffer = VertexBuffer::Create(newCap * sizeof(VertexWidgetQuad));
            m_VertexBufferCapacity = newCap;
        }

        if (indexCount > m_IndexBufferCapacity)
        {
            const size_t newCap = std::max(indexCount, m_IndexBufferCapacity > 0 ? m_IndexBufferCapacity * 2 : size_t(8192));
            m_IndexBuffer = IndexBuffer::Create(newCap * sizeof(uint32_t));
            m_IndexBufferCapacity = newCap;
        }
    }

    void RmlUiRenderInterface::BeginFrame(nri::CommandBuffer *cmd, RenderTarget *framebuffer, const glm::mat4 &projection, const glm::mat4 &view)
    {
        m_Cmd = cmd;
        m_Framebuffer = framebuffer;
        m_Projection = projection;
        m_View = view;
        m_HasTransform = false;
        m_Transform = glm::mat4(1.0f);
        m_ScissorEnabled = false;
        m_ScissorRect = {};

        m_FrameVertices.clear();
        m_FrameIndices.clear();
        m_DrawBatches.clear();
    }

    void RmlUiRenderInterface::EndFrame()
    {
        if (!m_Cmd || !m_Framebuffer || m_FrameIndices.empty() || m_FrameVertices.empty())
        {
            m_Cmd = nullptr;
            m_Framebuffer = nullptr;
            return;
        }

        EnsureBuffers(m_FrameVertices.size(), m_FrameIndices.size());

        RmlUiCameraBufferData cameraData{ m_Projection, m_View, glm::vec4(0.0f, 0.0f, 0.0f, 1.0f) };
        m_CameraBuffer->SetData(Buffer(&cameraData, sizeof(cameraData)));
        m_VertexBuffer->SetData(Buffer(m_FrameVertices.data(), m_FrameVertices.size() * sizeof(VertexWidgetQuad)));
        m_IndexBuffer->SetData(Buffer(m_FrameIndices.data(), m_FrameIndices.size() * sizeof(uint32_t)));

        auto &nri = DeviceManager::GetInstance()->GetNRI();

        const bool startedRendering = !m_Framebuffer->IsRendering();
        if (startedRendering)
        {
            m_Framebuffer->BeginRendering(m_Cmd, false, false);
        }

        Ref<GraphicsPipeline> gp = GetRmlUiPipelineForFB(m_Framebuffer);
        Ref<BindingSet> bindingSet = GetRmlUiBindingSet(gp->GetPipelineLayout(), m_CameraBuffer);

        nri.CmdSetPipelineLayout(*m_Cmd, nri::BindPoint::GRAPHICS, *gp->GetPipelineLayout());
        nri.CmdSetPipeline(*m_Cmd, *gp->GetHandle());

        nri::SetDescriptorSetDesc set0Desc = {};
        set0Desc.setIndex = 0;
        set0Desc.descriptorSet = bindingSet->GetHandle();
        set0Desc.bindPoint = nri::BindPoint::GRAPHICS;
        nri.CmdSetDescriptorSet(*m_Cmd, set0Desc);

        nri::SetDescriptorSetDesc set1Desc = {};
        set1Desc.setIndex = 1;
        set1Desc.descriptorSet = BindlessSystem::GetDescriptorSet();
        set1Desc.bindPoint = nri::BindPoint::GRAPHICS;
        nri.CmdSetDescriptorSet(*m_Cmd, set1Desc);

        nri::VertexBufferDesc vbDesc = {};
        vbDesc.buffer = m_VertexBuffer->GetHandle();
        vbDesc.offset = 0;
        vbDesc.stride = sizeof(VertexWidgetQuad);
        nri.CmdSetVertexBuffers(*m_Cmd, 0, &vbDesc, 1);
        nri.CmdSetIndexBuffer(*m_Cmd, *m_IndexBuffer->GetHandle(), 0, nri::IndexType::UINT32);

        const int32_t fbWidth = static_cast<int32_t>(std::max(1u, m_Framebuffer->GetWidth()));
        const int32_t fbHeight = static_cast<int32_t>(std::max(1u, m_Framebuffer->GetHeight()));

        for (const DrawBatch &batch : m_DrawBatches)
        {
            if (batch.indexCount == 0)
            {
                continue;
            }

            nri::Rect scissor = { 0, 0, static_cast<nri::Dim_t>(fbWidth), static_cast<nri::Dim_t>(fbHeight) };
            if (batch.scissorEnabled)
            {
                const glm::vec4 minCorner = m_View * glm::vec4(static_cast<float>(batch.scissorRect.Left()), static_cast<float>(batch.scissorRect.Top()), 0.0f, 1.0f);
                const glm::vec4 maxCorner = m_View * glm::vec4(static_cast<float>(batch.scissorRect.Right()), static_cast<float>(batch.scissorRect.Bottom()), 0.0f, 1.0f);

                const int32_t x0 = std::clamp(static_cast<int32_t>(std::floor(std::min(minCorner.x, maxCorner.x))), 0, fbWidth);
                const int32_t y0 = std::clamp(static_cast<int32_t>(std::floor(std::min(minCorner.y, maxCorner.y))), 0, fbHeight);
                const int32_t x1 = std::clamp(static_cast<int32_t>(std::ceil(std::max(minCorner.x, maxCorner.x))), 0, fbWidth);
                const int32_t y1 = std::clamp(static_cast<int32_t>(std::ceil(std::max(minCorner.y, maxCorner.y))), 0, fbHeight);

                if (x1 <= x0 || y1 <= y0)
                {
                    continue;
                }

                scissor.x = static_cast<int16_t>(x0);
                scissor.y = static_cast<int16_t>(y0);
                scissor.width = static_cast<nri::Dim_t>(x1 - x0);
                scissor.height = static_cast<nri::Dim_t>(y1 - y0);
            }

            nri.CmdSetScissors(*m_Cmd, &scissor, 1);

            nri::DrawIndexedDesc drawDesc = {};
            drawDesc.indexNum = batch.indexCount;
            drawDesc.instanceNum = 1;
            drawDesc.baseIndex = batch.indexOffset;
            nri.CmdDrawIndexed(*m_Cmd, drawDesc);
        }

        const nri::Rect fullScissor = { 0, 0, static_cast<nri::Dim_t>(fbWidth), static_cast<nri::Dim_t>(fbHeight) };
        nri.CmdSetScissors(*m_Cmd, &fullScissor, 1);

        if (startedRendering)
        {
            m_Framebuffer->EndRendering(m_Cmd);
        }

        m_Cmd = nullptr;
        m_Framebuffer = nullptr;
    }

    Rml::CompiledGeometryHandle RmlUiRenderInterface::CompileGeometry(Rml::Span<const Rml::Vertex> vertices, Rml::Span<const int> indices)
    {
        if (vertices.empty() || indices.empty())
        {
            return 0;
        }

        CompiledGeometryData data;
        data.vertices.assign(vertices.begin(), vertices.end());
        data.indices.reserve(indices.size());
        for (int idx : indices)
        {
            data.indices.push_back(static_cast<uint32_t>(idx));
        }

        const Rml::CompiledGeometryHandle handle = static_cast<Rml::CompiledGeometryHandle>(m_NextGeometryHandle++);
        m_Geometries.emplace(handle, std::move(data));
        return handle;
    }

    void RmlUiRenderInterface::RenderGeometry(Rml::CompiledGeometryHandle geometry, Rml::Vector2f translation, Rml::TextureHandle texture)
    {
        auto it = m_Geometries.find(geometry);
        if (it == m_Geometries.end())
        {
            return;
        }

        const CompiledGeometryData &geom = it->second;
        if (geom.vertices.empty() || geom.indices.empty())
        {
            return;
        }

        uint32_t texIndex = Renderer::GetWhiteTexture() ? Renderer::GetWhiteTexture()->GetBindlessIndex() : 0;
        if (texture != 0)
        {
            if (auto texIt = m_Textures.find(texture); texIt != m_Textures.end() && texIt->second && texIt->second->GetHandle())
            {
                texIndex = texIt->second->GetBindlessIndex();
            }
        }

        const uint32_t baseVertex = static_cast<uint32_t>(m_FrameVertices.size());
        const uint32_t indexOffset = static_cast<uint32_t>(m_FrameIndices.size());

        m_FrameVertices.reserve(m_FrameVertices.size() + geom.vertices.size());
        for (const Rml::Vertex &v : geom.vertices)
        {
            glm::vec4 pos(v.position.x + translation.x, v.position.y + translation.y, 0.0f, 1.0f);
            if (m_HasTransform)
            {
                pos = m_Transform * pos;
            }

            VertexWidgetQuad outV;
            outV.position = glm::vec3(pos);
            outV.texCoord = glm::vec2(v.tex_coord.x, v.tex_coord.y);
            outV.tilingFactor = glm::vec2(1.0f, 1.0f);
            outV.color = glm::vec4(
                static_cast<float>(v.colour.red) / 255.0f,
                static_cast<float>(v.colour.green) / 255.0f,
                static_cast<float>(v.colour.blue) / 255.0f,
                static_cast<float>(v.colour.alpha) / 255.0f);
            outV.texIndex = texIndex;
            m_FrameVertices.push_back(outV);
        }

        m_FrameIndices.reserve(m_FrameIndices.size() + geom.indices.size());
        for (uint32_t idx : geom.indices)
        {
            m_FrameIndices.push_back(baseVertex + idx);
        }

        const uint32_t indexCount = static_cast<uint32_t>(geom.indices.size());
        if (!m_DrawBatches.empty())
        {
            DrawBatch &prev = m_DrawBatches.back();
            const bool sameScissor = (prev.scissorEnabled == m_ScissorEnabled) &&
                (!m_ScissorEnabled || prev.scissorRect == m_ScissorRect);
            if (sameScissor && prev.indexOffset + prev.indexCount == indexOffset)
            {
                prev.indexCount += indexCount;
                return;
            }
        }

        DrawBatch batch;
        batch.indexOffset = indexOffset;
        batch.indexCount = indexCount;
        batch.scissorEnabled = m_ScissorEnabled;
        batch.scissorRect = m_ScissorRect;
        m_DrawBatches.push_back(batch);
    }

    void RmlUiRenderInterface::ReleaseGeometry(Rml::CompiledGeometryHandle geometry)
    {
        m_Geometries.erase(geometry);
    }

    Rml::TextureHandle RmlUiRenderInterface::LoadTexture(Rml::Vector2i &texture_dimensions, const Rml::String &source)
    {
        Rml::FileInterface *fileInterface = Rml::GetFileInterface();
        if (!fileInterface)
        {
            return 0;
        }

        Rml::FileHandle fh = fileInterface->Open(source);
        if (!fh)
        {
            return 0;
        }

        const size_t length = fileInterface->Length(fh);
        if (length == 0)
        {
            fileInterface->Close(fh);
            return 0;
        }

        std::vector<uint8_t> encoded(length);
        const size_t bytesRead = fileInterface->Read(encoded.data(), length, fh);
        fileInterface->Close(fh);
        if (bytesRead == 0)
        {
            return 0;
        }

        int width = 0;
        int height = 0;
        int channels = 0;
        stbi_uc *pixels = stbi_load_from_memory(encoded.data(), static_cast<int>(bytesRead), &width, &height, &channels, 4);
        if (!pixels || width <= 0 || height <= 0)
        {
            if (pixels)
            {
                stbi_image_free(pixels);
            }
            return 0;
        }

        const size_t pixelCount = static_cast<size_t>(width) * static_cast<size_t>(height);
        for (size_t i = 0; i < pixelCount; ++i)
        {
            uint8_t *p = pixels + i * 4;
            const uint32_t a = p[3];
            p[0] = static_cast<uint8_t>((static_cast<uint32_t>(p[0]) * a + 127u) / 255u);
            p[1] = static_cast<uint8_t>((static_cast<uint32_t>(p[1]) * a + 127u) / 255u);
            p[2] = static_cast<uint8_t>((static_cast<uint32_t>(p[2]) * a + 127u) / 255u);
        }

        texture_dimensions = { width, height };
        const Rml::TextureHandle handle = GenerateTexture(Rml::Span<const Rml::byte>(pixels, pixelCount * 4), texture_dimensions);
        stbi_image_free(pixels);
        return handle;
    }

    Rml::TextureHandle RmlUiRenderInterface::GenerateTexture(Rml::Span<const Rml::byte> source, Rml::Vector2i source_dimensions)
    {
        if (source.empty() || source_dimensions.x <= 0 || source_dimensions.y <= 0)
        {
            return 0;
        }

        TextureCreateInfo createInfo = {};
        createInfo.width = static_cast<uint32_t>(source_dimensions.x);
        createInfo.height = static_cast<uint32_t>(source_dimensions.y);
        createInfo.mipLevels = 1;
        createInfo.format = nri::Format::RGBA8_UNORM;
        createInfo.initialAccess = nri::AccessBits::SHADER_RESOURCE;
        createInfo.initialLayout = nri::Layout::SHADER_RESOURCE;
        createInfo.initialStages = nri::StageBits::ALL;
        createInfo.keepInitialState = true;
        createInfo.bindless = true;
        createInfo.samplerLinearFiltering = true;

        Ref<Texture> tex = Texture::Create(createInfo, "[RmlUi] Texture");
        if (!tex)
        {
            return 0;
        }

        const uint32_t rowPitch = createInfo.width * 4u;
        const uint32_t slicePitch = rowPitch * createInfo.height;
        if (!tex->UploadRawData(source.data(), rowPitch, slicePitch, 0, 0))
        {
            return 0;
        }

        const Rml::TextureHandle handle = static_cast<Rml::TextureHandle>(m_NextTextureHandle++);
        m_Textures.emplace(handle, tex);
        return handle;
    }

    void RmlUiRenderInterface::ReleaseTexture(Rml::TextureHandle texture)
    {
        m_Textures.erase(texture);
    }

    void RmlUiRenderInterface::EnableScissorRegion(bool enable)
    {
        m_ScissorEnabled = enable;
    }

    void RmlUiRenderInterface::SetScissorRegion(Rml::Rectanglei region)
    {
        m_ScissorRect = region;
    }

    void RmlUiRenderInterface::SetTransform(const Rml::Matrix4f *transform)
    {
        if (transform)
        {
            m_HasTransform = true;
            std::memcpy(&m_Transform, transform->data(), sizeof(glm::mat4));
        }
        else
        {
            m_HasTransform = false;
            m_Transform = glm::mat4(1.0f);
        }
    }

    // -------------------------------------------------------------------------
    // RmlUiSystemInterface
    // -------------------------------------------------------------------------
    RmlUiSystemInterface::RmlUiSystemInterface()
        : m_StartCounter(SDL_GetPerformanceCounter())
    {
        RefreshWindowHandle();
    }

    RmlUiSystemInterface::~RmlUiSystemInterface() = default;

    void RmlUiSystemInterface::RefreshWindowHandle()
    {
        Application *app = Application::GetInstance();
        Window *window = app ? app->GetWindow() : nullptr;
        SDL_Window *sdlWindow = window ? window->GetWindowHandle() : nullptr;
        if (sdlWindow)
        {
            m_SdlSystem = std::make_unique<SystemInterface_SDL>(sdlWindow);
        }
        else
        {
            m_SdlSystem.reset();
        }
    }

    double RmlUiSystemInterface::GetElapsedTime()
    {
        if (m_SdlSystem)
        {
            return m_SdlSystem->GetElapsedTime();
        }
        const double freq = static_cast<double>(SDL_GetPerformanceFrequency());
        return freq > 0.0 ? static_cast<double>(SDL_GetPerformanceCounter() - m_StartCounter) / freq : 0.0;
    }

    void RmlUiSystemInterface::SetMouseCursor(const Rml::String &cursor_name)
    {
        if (m_SdlSystem)
        {
            m_SdlSystem->SetMouseCursor(cursor_name);
        }
    }

    void RmlUiSystemInterface::SetClipboardText(const Rml::String &text)
    {
        if (m_SdlSystem)
        {
            m_SdlSystem->SetClipboardText(text);
        }
    }

    void RmlUiSystemInterface::GetClipboardText(Rml::String &text)
    {
        if (m_SdlSystem)
        {
            m_SdlSystem->GetClipboardText(text);
        }
    }

    void RmlUiSystemInterface::ActivateKeyboard(Rml::Vector2f caret_position, float line_height)
    {
        if (m_SdlSystem)
        {
            m_SdlSystem->ActivateKeyboard(caret_position, line_height);
        }
    }

    void RmlUiSystemInterface::DeactivateKeyboard()
    {
        if (m_SdlSystem)
        {
            m_SdlSystem->DeactivateKeyboard();
        }
    }

    bool RmlUiSystemInterface::LogMessage(Rml::Log::Type type, const Rml::String &message)
    {
        switch (type)
        {
        case Rml::Log::LT_ERROR:
        case Rml::Log::LT_ASSERT:
            LOG_ERROR("[RmlUi] {}", message);
            break;
        case Rml::Log::LT_WARNING:
            LOG_WARN("[RmlUi] {}", message);
            break;
        case Rml::Log::LT_INFO:
        case Rml::Log::LT_ALWAYS:
            LOG_INFO("[RmlUi] {}", message);
            break;
        case Rml::Log::LT_DEBUG:
        default:
            break;
        }
        return true;
    }

    // -------------------------------------------------------------------------
    // RmlUiFileInterface
    // -------------------------------------------------------------------------
    std::filesystem::path RmlUiFileInterface::ResolvePath(const std::string &path)
    {
        if (path.empty())
        {
            return {};
        }

        std::filesystem::path p(path);
        std::error_code ec;
        if (p.is_absolute() && std::filesystem::exists(p, ec))
        {
            return std::filesystem::weakly_canonical(p, ec);
        }

        if (Ref<Project> project = Project::GetActive())
        {
            std::filesystem::path candidate = project->GetAssetDirectory() / p;
            if (std::filesystem::exists(candidate, ec))
            {
                return std::filesystem::weakly_canonical(candidate, ec);
            }

            candidate = project->GetProjectFilepath(p);
            if (std::filesystem::exists(candidate, ec))
            {
                return std::filesystem::weakly_canonical(candidate, ec);
            }
        }

        std::filesystem::path resourcesCandidate = std::filesystem::path("resources") / p;
        if (std::filesystem::exists(resourcesCandidate, ec))
        {
            return std::filesystem::weakly_canonical(resourcesCandidate, ec);
        }

        if (std::filesystem::exists(p, ec))
        {
            return std::filesystem::weakly_canonical(p, ec);
        }

        return p;
    }

    Rml::FileHandle RmlUiFileInterface::Open(const Rml::String &path)
    {
        const std::filesystem::path resolved = ResolvePath(path);
        if (resolved.empty())
        {
            return 0;
        }

        FILE *fp = nullptr;
#ifdef _WIN32
        fp = _wfopen(resolved.wstring().c_str(), L"rb");
#else
        fp = std::fopen(resolved.string().c_str(), "rb");
#endif
        return reinterpret_cast<Rml::FileHandle>(fp);
    }

    void RmlUiFileInterface::Close(Rml::FileHandle file)
    {
        if (FILE *fp = reinterpret_cast<FILE *>(file))
        {
            std::fclose(fp);
        }
    }

    size_t RmlUiFileInterface::Read(void *buffer, size_t size, Rml::FileHandle file)
    {
        FILE *fp = reinterpret_cast<FILE *>(file);
        return fp ? std::fread(buffer, 1, size, fp) : 0;
    }

    bool RmlUiFileInterface::Seek(Rml::FileHandle file, long offset, int origin)
    {
        FILE *fp = reinterpret_cast<FILE *>(file);
        return fp ? (std::fseek(fp, offset, origin) == 0) : false;
    }

    size_t RmlUiFileInterface::Tell(Rml::FileHandle file)
    {
        FILE *fp = reinterpret_cast<FILE *>(file);
        if (!fp)
        {
            return 0;
        }
        const long pos = std::ftell(fp);
        return pos >= 0 ? static_cast<size_t>(pos) : 0;
    }

    size_t RmlUiFileInterface::Length(Rml::FileHandle file)
    {
        FILE *fp = reinterpret_cast<FILE *>(file);
        if (!fp)
        {
            return 0;
        }
        const long current = std::ftell(fp);
        std::fseek(fp, 0, SEEK_END);
        const long endPos = std::ftell(fp);
        std::fseek(fp, current >= 0 ? current : 0, SEEK_SET);
        return endPos >= 0 ? static_cast<size_t>(endPos) : 0;
    }
}
