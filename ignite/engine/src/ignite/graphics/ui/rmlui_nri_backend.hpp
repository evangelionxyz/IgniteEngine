// Copyright (c) 2026 Evangelion Manuhutu

#pragma once
#ifndef IGN_RMLUI_NRI_BACKEND_HPP
#define IGN_RMLUI_NRI_BACKEND_HPP

#include "ignite/core/base.hpp"
#include "ignite/core/types.hpp"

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
    class IndexBuffer;
    class RenderTarget;
    class Texture;
    class VertexBuffer;

    struct VertexRmlUi
    {
        glm::vec2 position;
        glm::vec2 texCoord;
        glm::vec4 color;
    };

    struct RmlPushConstants
    {
        uint32_t drawIndex = 0;
        uint32_t texIndex = 0;
        uint32_t maskTexIndex = 0;
        uint32_t flags = 0;
    };

    struct RmlDrawUniform
    {
        glm::mat4 transform = glm::mat4(1.0f);
        glm::vec4 translateAndParams = glm::vec4(0.0f);
        glm::vec4 clipOrColor0 = glm::vec4(0.0f);
        glm::vec4 colorParam = glm::vec4(0.0f);
        glm::mat4 colorMatrix = glm::mat4(1.0f);
        glm::ivec4 gradInfo = glm::ivec4(0);
        glm::vec4 gradPoints = glm::vec4(0.0f);
        glm::vec4 stopColors[16] = {};
        glm::vec4 stopPositions[4] = {};
    };

    enum class RmlShaderProgram : uint8_t
    {
        Color = 0,
        Texture,
        Gradient,
        Creation,
        Passthrough,
        ColorMatrix,
        Blur,
        DropShadow,
        BlendMask,
        ClipMask
    };

    enum class RmlPipelineBlend : uint8_t
    {
        PremultipliedAlpha = 0,
        Replace,
        None
    };

    enum class RmlStencilMode : uint8_t
    {
        Off = 0,
        TestEqual,
        WriteReplace,
        WriteIncr
    };

    class IGN_API RmlUiRenderInterface final : public Rml::RenderInterface
    {
    public:
        RmlUiRenderInterface();
        ~RmlUiRenderInterface() override;

        void BeginFrame(nri::CommandBuffer *cmd, RenderTarget *framebuffer, const glm::mat4 &projection, const glm::mat4 &view);
        void EndFrame();

        void SetSceneBackdropTextures(Texture *sceneColor, Texture *blurredSceneColor);
        bool HadBackdropFilterLastFrame() const { return m_UsedBackdropFilterLastFrame; }

        // Rml::RenderInterface - required
        Rml::CompiledGeometryHandle CompileGeometry(Rml::Span<const Rml::Vertex> vertices, Rml::Span<const int> indices) override;
        void RenderGeometry(Rml::CompiledGeometryHandle geometry, Rml::Vector2f translation, Rml::TextureHandle texture) override;
        void ReleaseGeometry(Rml::CompiledGeometryHandle geometry) override;

        Rml::TextureHandle LoadTexture(Rml::Vector2i &texture_dimensions, const Rml::String &source) override;
        Rml::TextureHandle GenerateTexture(Rml::Span<const Rml::byte> source, Rml::Vector2i source_dimensions) override;
        void ReleaseTexture(Rml::TextureHandle texture) override;

        void EnableScissorRegion(bool enable) override;
        void SetScissorRegion(Rml::Rectanglei region) override;

        // Rml::RenderInterface - optional advanced features
        void EnableClipMask(bool enable) override;
        void RenderToClipMask(Rml::ClipMaskOperation operation, Rml::CompiledGeometryHandle geometry, Rml::Vector2f translation) override;
        void SetTransform(const Rml::Matrix4f *transform) override;

        Rml::LayerHandle PushLayer() override;
        void CompositeLayers(Rml::LayerHandle source, Rml::LayerHandle destination, Rml::BlendMode blend_mode, Rml::Span<const Rml::CompiledFilterHandle> filters) override;
        void PopLayer() override;

        Rml::TextureHandle SaveLayerAsTexture() override;
        Rml::CompiledFilterHandle SaveLayerAsMaskImage() override;

        Rml::CompiledFilterHandle CompileFilter(const Rml::String &name, const Rml::Dictionary &parameters) override;
        void ReleaseFilter(Rml::CompiledFilterHandle filter) override;

        Rml::CompiledShaderHandle CompileShader(const Rml::String &name, const Rml::Dictionary &parameters) override;
        void RenderShader(Rml::CompiledShaderHandle shader, Rml::CompiledGeometryHandle geometry, Rml::Vector2f translation, Rml::TextureHandle texture) override;
        void ReleaseShader(Rml::CompiledShaderHandle shader) override;

        static void ClearCache();

    private:
        struct CompiledGeometryData
        {
            std::vector<Rml::Vertex> vertices;
            std::vector<uint32_t> indices;
        };

        enum class RmlCommandType : uint8_t
        {
            DrawGeometry = 0,
            ClearLayer,
            CopyLayerToTarget
        };

        struct RmlCommand
        {
            RmlCommandType type = RmlCommandType::DrawGeometry;
            RmlShaderProgram program = RmlShaderProgram::Color;
            RmlPipelineBlend blend = RmlPipelineBlend::PremultipliedAlpha;
            RmlStencilMode stencilMode = RmlStencilMode::Off;
            uint8_t stencilRef = 0;

            bool scissorEnabled = false;
            Rml::Rectanglei scissorRect = {};

            uint32_t targetLayer = 0;     // 0 = base framebuffer, >0 = m_LayerPool[targetLayer - 1]
            uint32_t indexOffset = 0;
            uint32_t indexCount = 0;
            uint32_t drawUniformIndex = 0;
            uint32_t texIndex = 0;
            uint32_t maskTexIndex = 0;
            uint32_t flags = 0;

            // ClearLayer options
            bool clearColor = false;
            bool clearStencil = false;
            uint8_t clearStencilValue = 0;

            // CopyLayerToTarget (SaveLayerAsTexture / MaskImage)
            Ref<RenderTarget> copyDstRT;
            uint32_t copySrcLayer = 0;
        };

        static constexpr uint32_t kFrameSlots = 4;
        struct FrameBufferSlot
        {
            Ref<VertexBuffer> vertexBuffer;
            Ref<IndexBuffer> indexBuffer;
            size_t vertexBufferCapacity = 0;
            size_t indexBufferCapacity = 0;

            nri::Buffer *uniformBuffer = nullptr;
            nri::Descriptor *uniformSRV = nullptr;
            uint8_t *uniformMapped = nullptr;
            size_t uniformBufferCapacity = 0;
        };

        void EnsureBuffers(size_t vertexCount, size_t indexCount, size_t uniformCount);
        void DestroyUniformBuffer(FrameBufferSlot &slot);
        void DestroyAllUniformBuffers();

        RenderTarget *ResolveLayerTarget(uint32_t layerIndex) const;
        uint32_t AcquireLayerSlot();
        Rml::Rectanglei ProjectScissorToFramebuffer(const Rml::Rectanglei &rmlRect) const;
        uint32_t AppendFullscreenQuadGeometry(const glm::vec2 &posMin, const glm::vec2 &posMax, const glm::vec2 &uvMin, const glm::vec2 &uvMax, uint32_t &outIndexOffset);
        uint32_t AppendGeometry(const CompiledGeometryData &geom, const RmlDrawUniform &uniform, uint32_t &outIndexOffset);
        uint32_t AppendUniform(const RmlDrawUniform &uniform);

        void RecordDraw(
            RmlShaderProgram program,
            RmlPipelineBlend blend,
            RmlStencilMode stencilMode,
            uint8_t stencilRef,
            uint32_t targetLayer,
            uint32_t indexOffset,
            uint32_t indexCount,
            uint32_t drawUniformIndex,
            uint32_t texIndex,
            uint32_t maskTexIndex = 0,
            bool scissorEnabled = false,
            const Rml::Rectanglei &scissorRect = {},
            uint32_t flags = 0);

        void RenderBlurPass(
            float sigma,
            uint32_t srcTexIndex,
            uint32_t dstLayerSlot,
            const Rml::Rectanglei &scissorRect,
            bool useScissor);

        nri::CommandBuffer *m_Cmd = nullptr;
        RenderTarget *m_Framebuffer = nullptr;
        uint32_t m_FramebufferWidth = 1;
        uint32_t m_FramebufferHeight = 1;

        glm::mat4 m_Projection = glm::mat4(1.0f);
        glm::mat4 m_View = glm::mat4(1.0f);

        bool m_HasTransform = false;
        glm::mat4 m_Transform = glm::mat4(1.0f);
        bool m_ScissorEnabled = false;
        Rml::Rectanglei m_ScissorRect = {};

        bool m_ClipMaskEnabled = false;
        uint8_t m_StencilTestRef = 0;

        std::vector<uint32_t> m_LayerStack; // stores layer slot indices (0 = base framebuffer)
        std::vector<Ref<RenderTarget>> m_LayerPool;
        std::vector<bool> m_LayerSlotInUse;
        std::vector<Ref<RenderTarget>> m_SavedLayerRTs;

        std::vector<VertexRmlUi> m_FrameVertices;
        std::vector<uint32_t> m_FrameIndices;
        std::vector<RmlDrawUniform> m_FrameUniforms;
        std::vector<RmlCommand> m_FrameCommands;

        FrameBufferSlot m_FrameSlots[kFrameSlots];
        uint32_t m_CurrentSlot = 0;

        uint64_t m_NextGeometryHandle = 1;
        uint32_t m_SceneBackdropTexIndex = 0;
        uint32_t m_SceneBackdropBlurredTexIndex = 0;
        bool m_UsedBackdropFilterThisFrame = false;
        bool m_UsedBackdropFilterLastFrame = false;
        uint64_t m_NextTextureHandle = 1;
        std::unordered_map<Rml::CompiledGeometryHandle, CompiledGeometryData> m_Geometries;
        std::unordered_map<Rml::TextureHandle, Ref<Texture>> m_Textures;
    };

    struct RmlUiDiagnostic
    {
        uint64_t id = 0;
        std::string level;
        std::string message;
        std::string file;
        int line = 0;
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

        static std::vector<RmlUiDiagnostic> GetDiagnostics(uint64_t sinceId = 0);
        static uint64_t GetLatestDiagnosticId();
        static void ClearDiagnostics();

    private:
        std::unique_ptr<SystemInterface_SDL> m_SdlSystem;
        uint64_t m_StartCounter = 0;
    };

    class IGN_API RmlUiFileInterface final : public Rml::FileInterface
    {
    public:
        ~RmlUiFileInterface() override;

        Rml::FileHandle Open(const Rml::String &path) override;
        void Close(Rml::FileHandle file) override;
        size_t Read(void *buffer, size_t size, Rml::FileHandle file) override;
        bool Seek(Rml::FileHandle file, long offset, int origin) override;
        size_t Tell(Rml::FileHandle file) override;
        size_t Length(Rml::FileHandle file) override;

        static std::filesystem::path ResolvePath(const std::string &path);
        static std::string SanitizeDocumentUrl(const std::string &path);
    };
}

#endif
