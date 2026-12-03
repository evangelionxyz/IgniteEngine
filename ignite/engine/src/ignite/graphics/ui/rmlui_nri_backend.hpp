// Copyright (c) 2026 Evangelion Manuhutu

#pragma once
#ifndef IGN_RMLUI_NRI_BACKEND_HPP
#define IGN_RMLUI_NRI_BACKEND_HPP

#include "ignite/core/types.hpp"
#include "ignite/graphics/vertex_data.hpp"

#include <RmlUi/Core/FileInterface.h>
#include <RmlUi/Core/RenderInterface.h>
#include <RmlUi/Core/SystemInterface.h>

#include <NRI.h>
#include <glm/glm.hpp>

#include <cstdint>
#include <filesystem>
#include <memory>
#include <unordered_map>
#include <vector>

class SystemInterface_SDL;

namespace ignite
{
    class ConstantBuffer;
    class IndexBuffer;
    class RenderTarget;
    class Texture;
    class VertexBuffer;

    class IGN_API RmlUiRenderInterface final : public Rml::RenderInterface
    {
    public:
        RmlUiRenderInterface();
        ~RmlUiRenderInterface() override;

        void BeginFrame(nri::CommandBuffer *cmd, RenderTarget *framebuffer, const glm::mat4 &projection, const glm::mat4 &view);
        void EndFrame();

        // Rml::RenderInterface
        Rml::CompiledGeometryHandle CompileGeometry(Rml::Span<const Rml::Vertex> vertices, Rml::Span<const int> indices) override;
        void RenderGeometry(Rml::CompiledGeometryHandle geometry, Rml::Vector2f translation, Rml::TextureHandle texture) override;
        void ReleaseGeometry(Rml::CompiledGeometryHandle geometry) override;

        Rml::TextureHandle LoadTexture(Rml::Vector2i &texture_dimensions, const Rml::String &source) override;
        Rml::TextureHandle GenerateTexture(Rml::Span<const Rml::byte> source, Rml::Vector2i source_dimensions) override;
        void ReleaseTexture(Rml::TextureHandle texture) override;

        void EnableScissorRegion(bool enable) override;
        void SetScissorRegion(Rml::Rectanglei region) override;
        void SetTransform(const Rml::Matrix4f *transform) override;

        static void ClearCache();

    private:
        struct CompiledGeometryData
        {
            std::vector<Rml::Vertex> vertices;
            std::vector<uint32_t> indices;
        };

        struct DrawBatch
        {
            uint32_t indexOffset = 0;
            uint32_t indexCount = 0;
            bool scissorEnabled = false;
            Rml::Rectanglei scissorRect = {};
        };

        void EnsureBuffers(size_t vertexCount, size_t indexCount);

        nri::CommandBuffer *m_Cmd = nullptr;
        RenderTarget *m_Framebuffer = nullptr;
        glm::mat4 m_Projection = glm::mat4(1.0f);
        glm::mat4 m_View = glm::mat4(1.0f);

        bool m_HasTransform = false;
        glm::mat4 m_Transform = glm::mat4(1.0f);
        bool m_ScissorEnabled = false;
        Rml::Rectanglei m_ScissorRect = {};

        std::vector<VertexWidgetQuad> m_FrameVertices;
        std::vector<uint32_t> m_FrameIndices;
        std::vector<DrawBatch> m_DrawBatches;

        Ref<ConstantBuffer> m_CameraBuffer;
        Ref<VertexBuffer> m_VertexBuffer;
        Ref<IndexBuffer> m_IndexBuffer;
        size_t m_VertexBufferCapacity = 0;
        size_t m_IndexBufferCapacity = 0;

        uint64_t m_NextGeometryHandle = 1;
        uint64_t m_NextTextureHandle = 1;
        std::unordered_map<Rml::CompiledGeometryHandle, CompiledGeometryData> m_Geometries;
        std::unordered_map<Rml::TextureHandle, Ref<Texture>> m_Textures;
    };

    class IGN_API RmlUiSystemInterface final : public Rml::SystemInterface
    {
    public:
        RmlUiSystemInterface();
        ~RmlUiSystemInterface() override;

        void RefreshWindowHandle();

        double GetElapsedTime() override;
        void SetMouseCursor(const Rml::String &cursor_name) override;
        void SetClipboardText(const Rml::String &text) override;
        void GetClipboardText(Rml::String &text) override;
        void ActivateKeyboard(Rml::Vector2f caret_position, float line_height) override;
        void DeactivateKeyboard() override;
        bool LogMessage(Rml::Log::Type type, const Rml::String &message) override;

    private:
        std::unique_ptr<SystemInterface_SDL> m_SdlSystem;
        uint64_t m_StartCounter = 0;
    };

    class IGN_API RmlUiFileInterface final : public Rml::FileInterface
    {
    public:
        Rml::FileHandle Open(const Rml::String &path) override;
        void Close(Rml::FileHandle file) override;
        size_t Read(void *buffer, size_t size, Rml::FileHandle file) override;
        bool Seek(Rml::FileHandle file, long offset, int origin) override;
        size_t Tell(Rml::FileHandle file) override;
        size_t Length(Rml::FileHandle file) override;

        static std::filesystem::path ResolvePath(const std::string &path);
    };
}

#endif
