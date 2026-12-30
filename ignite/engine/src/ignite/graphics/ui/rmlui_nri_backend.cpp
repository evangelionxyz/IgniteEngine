// Copyright (c) 2026 Evangelion Manuhutu

#include "ignite_pch.hpp"

#include "rmlui_nri_backend.hpp"

#include "ignite/core/application.hpp"
#include "ignite/core/device/device_manager.hpp"
#include "ignite/core/log.hpp"
#include "ignite/core/logger.hpp"
#include "ignite/graphics/bindless_system.hpp"
#include "ignite/graphics/binding_set.hpp"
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
#include <RmlUi/Core/DecorationTypes.h>
#include <RmlUi/Core/Log.h>
#include <RmlUi_Platform_SDL.h>
#include <SDL3/SDL.h>
#include <glm/gtc/matrix_transform.hpp>
#include <stb_image.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <deque>
#include <mutex>
#include <regex>

namespace ignite
{
    namespace
    {
        constexpr int kMaxGradientStops = 16;

        enum class FilterType : uint8_t
        {
            Invalid = 0,
            Passthrough,
            Blur,
            DropShadow,
            ColorMatrix,
            MaskImage
        };

        struct CompiledFilter
        {
            FilterType type = FilterType::Invalid;
            float blendFactor = 1.0f;
            float sigma = 0.0f;
            glm::vec2 offset = glm::vec2(0.0f);
            glm::vec4 color = glm::vec4(0.0f);
            glm::mat4 colorMatrix = glm::mat4(1.0f);
            uint32_t maskTexIndex = 0;
        };

        enum class CompiledShaderType : uint8_t
        {
            Invalid = 0,
            Gradient,
            Creation
        };

        struct CompiledShaderData
        {
            CompiledShaderType type = CompiledShaderType::Invalid;
            int gradientFunction = 0;
            glm::vec2 p = glm::vec2(0.0f);
            glm::vec2 v = glm::vec2(0.0f);
            glm::vec2 dimensions = glm::vec2(0.0f);
            std::vector<glm::vec4> stopColors;
            std::vector<float> stopPositions;
        };

        struct RmlPipelineKey
        {
            FramebufferKey fb;
            uint32_t variant = 0;

            bool operator==(const RmlPipelineKey &other) const noexcept
            {
                return fb == other.fb && variant == other.variant;
            }
        };

        struct RmlPipelineKeyHash
        {
            size_t operator()(const RmlPipelineKey &k) const noexcept
            {
                size_t h = FramebufferKeyHash{}(k.fb);
                h ^= std::hash<uint32_t>{}(k.variant) + 0x9e3779b9 + (h << 6) + (h >> 2);
                return h;
            }
        };

        static uint32_t MakePipelineVariantKey(RmlShaderProgram program, RmlPipelineBlend blend, RmlStencilMode stencil)
        {
            return (static_cast<uint32_t>(program) & 0xFFu)
                | ((static_cast<uint32_t>(blend) & 0xFFu) << 8)
                | ((static_cast<uint32_t>(stencil) & 0xFFu) << 16);
        }

        static bool HasStencilFormat(nri::Format fmt)
        {
            return fmt == nri::Format::D24_UNORM_S8_UINT || fmt == nri::Format::D32_SFLOAT_S8_UINT;
        }

        static std::unordered_map<RmlPipelineKey, Ref<GraphicsPipeline>, RmlPipelineKeyHash> s_RmlUiPSOCache;
        static std::unordered_map<CameraBindingKey, Ref<BindingSet>, CameraBindingKeyHash> s_RmlUiBindingSetCache;
        static nri::Descriptor *s_RmlUiPointSampler = nullptr;

        static nri::Descriptor *GetOrCreateRmlUiPointSampler()
        {
            if (s_RmlUiPointSampler)
                return s_RmlUiPointSampler;

            auto *dm = DeviceManager::GetInstance();
            if (!dm || !dm->GetDevice())
                return nullptr;

            nri::SamplerDesc desc = {};
            desc.filters = { nri::Filter::NEAREST, nri::Filter::NEAREST, nri::Filter::NEAREST };
            desc.addressModes = { nri::AddressMode::CLAMP_TO_EDGE, nri::AddressMode::CLAMP_TO_EDGE, nri::AddressMode::CLAMP_TO_EDGE };
            desc.mipMax = 16.0f;
            if (dm->GetCoreInterface().CreateSampler(*dm->GetDevice(), desc, s_RmlUiPointSampler) != nri::Result::SUCCESS)
                s_RmlUiPointSampler = nullptr;
            return s_RmlUiPointSampler;
        }

        static std::mutex s_DiagnosticsMutex;
        static std::deque<RmlUiDiagnostic> s_DiagnosticsRing;
        static uint64_t s_NextDiagnosticId = 1;
        static constexpr size_t kMaxDiagnosticsCount = 256;

        static void ParseDiagnosticLocation(const std::string &msg, std::string &outFile, int &outLine)
        {
            outFile.clear();
            outLine = 0;

            static const std::regex kColonPattern(R"(([^\s:'"]+\.(?:rml|rcss|html|htm|css)):(\d+))", std::regex::icase);
            std::smatch m;
            if (std::regex_search(msg, m, kColonPattern))
            {
                outFile = m[1].str();
                outLine = std::atoi(m[2].str().c_str());
                return;
            }

            static const std::regex kLinePattern(R"((?:in|at)\s+([^\s:'"]+\.(?:rml|rcss|html|htm|css))[^\d]{0,16}line\s+(\d+))", std::regex::icase);
            if (std::regex_search(msg, m, kLinePattern))
            {
                outFile = m[1].str();
                outLine = std::atoi(m[2].str().c_str());
                return;
            }

            static const std::regex kFileOnly(R"(([^\s:'"]+\.(?:rml|rcss|html|htm|css)))", std::regex::icase);
            if (std::regex_search(msg, m, kFileOnly))
            {
                outFile = m[1].str();
            }

            static const std::regex kLineOnly(R"(line\s+(\d+))", std::regex::icase);
            if (std::regex_search(msg, m, kLineOnly))
            {
                outLine = std::atoi(m[1].str().c_str());
            }
        }

        static const char *GetPixelShaderPath(RmlShaderProgram program)
        {
            switch (program)
            {
            case RmlShaderProgram::Color:       return "resources/shaders/rmlui_color.pixel.hlsl";
            case RmlShaderProgram::Texture:     return "resources/shaders/rmlui_texture.pixel.hlsl";
            case RmlShaderProgram::Gradient:    return "resources/shaders/rmlui_gradient.pixel.hlsl";
            case RmlShaderProgram::Creation:    return "resources/shaders/rmlui_creation.pixel.hlsl";
            case RmlShaderProgram::Passthrough: return "resources/shaders/rmlui_passthrough.pixel.hlsl";
            case RmlShaderProgram::ColorMatrix: return "resources/shaders/rmlui_color_matrix.pixel.hlsl";
            case RmlShaderProgram::Blur:        return "resources/shaders/rmlui_blur.pixel.hlsl";
            case RmlShaderProgram::DropShadow:  return "resources/shaders/rmlui_drop_shadow.pixel.hlsl";
            case RmlShaderProgram::BlendMask:   return "resources/shaders/rmlui_blend_mask.pixel.hlsl";
            case RmlShaderProgram::ClipMask:    return "resources/shaders/rmlui_color.pixel.hlsl";
            default:                            return "resources/shaders/rmlui_color.pixel.hlsl";
            }
        }

        static Ref<GraphicsPipeline> GetRmlUiPipelineForFB(
            RenderTarget *framebuffer,
            RmlShaderProgram program,
            RmlPipelineBlend blend,
            RmlStencilMode stencil)
        {
            const FramebufferKey fbKey = MakeFramebufferKey(framebuffer);
            const RmlStencilMode effectiveStencil = HasStencilFormat(fbKey.depthFormat) ? stencil : RmlStencilMode::Off;
            const RmlPipelineKey key{ fbKey, MakePipelineVariantKey(program, blend, effectiveStencil) };

            if (auto it = s_RmlUiPSOCache.find(key); it != s_RmlUiPSOCache.end())
            {
                return it->second;
            }

            GraphicsPipelineParams params;
            params.enableDepthWrite = false;
            params.enableDepthTest = false;
            params.fillMode = nri::FillMode::SOLID;
            params.cullMode = nri::CullMode::NONE;
            params.depthFunc = nri::CompareOp::ALWAYS;

            if (blend == RmlPipelineBlend::PremultipliedAlpha)
            {
                params.enableBlend = true;
                params.srcBlend = nri::BlendFactor::ONE;
                params.destBlend = nri::BlendFactor::ONE_MINUS_SRC_ALPHA;
                params.srcBlendAlpha = nri::BlendFactor::ONE;
                params.destBlendAlpha = nri::BlendFactor::ONE_MINUS_SRC_ALPHA;
            }
            else if (blend == RmlPipelineBlend::Replace)
            {
                params.enableBlend = false;
                params.srcBlend = nri::BlendFactor::ONE;
                params.destBlend = nri::BlendFactor::ZERO;
                params.srcBlendAlpha = nri::BlendFactor::ONE;
                params.destBlendAlpha = nri::BlendFactor::ZERO;
            }
            else
            {
                params.enableBlend = false;
            }

            if (program == RmlShaderProgram::ClipMask)
            {
                for (auto &mask : params.colorWriteMask)
                {
                    mask = nri::ColorWriteBits::NONE;
                }
            }

            if (effectiveStencil != RmlStencilMode::Off)
            {
                params.enableDepthStencil = true;
                params.stencilReadMask = 0xFF;
                params.stencilWriteMask = 0xFF;

                nri::StencilDesc st = {};
                st.failOp = nri::StencilOp::KEEP;
                st.depthFailOp = nri::StencilOp::KEEP;
                st.compareMask = 0xFF;
                st.writeMask = 0xFF;

                switch (effectiveStencil)
                {
                case RmlStencilMode::TestEqual:
                    st.compareOp = nri::CompareOp::EQUAL;
                    st.passOp = nri::StencilOp::KEEP;
                    st.writeMask = 0x00;
                    break;
                case RmlStencilMode::WriteReplace:
                    st.compareOp = nri::CompareOp::ALWAYS;
                    st.passOp = nri::StencilOp::REPLACE;
                    break;
                case RmlStencilMode::WriteIncr:
                    st.compareOp = nri::CompareOp::EQUAL;
                    st.passOp = nri::StencilOp::INCREMENT_AND_CLAMP;
                    break;
                default:
                    break;
                }

                params.frontFaceStencilDesc = st;
                params.backFaceStencilDesc = st;
            }
            else
            {
                params.enableDepthStencil = false;
            }

            BindingLayoutDesc bindingLayoutDesc;
            bindingLayoutDesc.SetVisibility(nri::StageBits::ALL);
            bindingLayoutDesc.AddItem(BindingLayoutItem::PushConstants(0, sizeof(RmlPushConstants)));
            bindingLayoutDesc.AddItem(BindingLayoutItem::StructuredBufferSRV(0));
            bindingLayoutDesc.AddItem(BindingLayoutItem::Sampler(0));
            bindingLayoutDesc.AddItem(BindingLayoutItem::Sampler(1));

            const char *vsPath = (program == RmlShaderProgram::Blur)
                ? "resources/shaders/rmlui_blur.vertex.hlsl"
                : "resources/shaders/rmlui.vertex.hlsl";
            const char *psPath = GetPixelShaderPath(program);

            Ref<Shader> vertexShader = Shader::Create(vsPath, UMBRA_SHADER_TYPE_VERTEX, true);
            Ref<Shader> pixelShader = Shader::Create(psPath, UMBRA_SHADER_TYPE_PIXEL, true);

            Ref<GraphicsPipeline> gp = GraphicsPipeline::Create("RmlUi Pipeline");
            gp->SetShaders({ vertexShader, pixelShader })
                .AddBindingLayout(bindingLayoutDesc)
                .AddBindingLayout(BindlessSystem::GetBindingLayout())
                .Build(framebuffer, params);

            s_RmlUiPSOCache.emplace(key, gp);
            return gp;
        }

        static Ref<BindingSet> GetRmlUiBindingSet(nri::PipelineLayout *pipelineLayout, nri::Descriptor *uniformSRV)
        {
            const CameraBindingKey key{ pipelineLayout, uniformSRV };
            if (auto it = s_RmlUiBindingSetCache.find(key); it != s_RmlUiBindingSetCache.end())
            {
                return it->second;
            }

            Ref<Texture> whiteTexture = Renderer::GetWhiteTexture();
            nri::Descriptor *linearSampler = whiteTexture ? whiteTexture->GetSampler() : nullptr;
            nri::Descriptor *pointSampler = GetOrCreateRmlUiPointSampler();
            if (!pointSampler)
                pointSampler = linearSampler;

            BindingSetDesc bindingSetDesc;
            bindingSetDesc.AddItem(BindingSetItem::StructuredBufferSRV(0, uniformSRV));
            bindingSetDesc.AddItem(BindingSetItem::Sampler(0, linearSampler));
            bindingSetDesc.AddItem(BindingSetItem::Sampler(1, pointSampler));

            Ref<BindingSet> bindingSet = BindingSet::Create("[RmlUiRenderInterface] BindingSet", pipelineLayout, 0, bindingSetDesc);
            s_RmlUiBindingSetCache.emplace(key, bindingSet);
            return bindingSet;
        }

        static Ref<RenderTarget> CreateRmlOffscreenRT(uint32_t width, uint32_t height, const std::string &name)
        {
            RenderTargetCreateInfo info = {};
            info.width = std::max(1u, width);
            info.height = std::max(1u, height);
            info.attachments = {
                FramebufferAttachments{ name + " DepthStencil", nri::Format::D32_SFLOAT_S8_UINT, nri::Layout::DEPTH_STENCIL_ATTACHMENT },
                FramebufferAttachments{ name + " Color", nri::Format::RGBA8_UNORM, nri::Layout::COLOR_ATTACHMENT },
            };
            return RenderTarget::Create(info, name);
        }

        static glm::vec4 ColourPremultipliedToVec4(const Rml::ColourbPremultiplied &p)
        {
            return glm::vec4(
                static_cast<float>(p.red) / 255.0f,
                static_cast<float>(p.green) / 255.0f,
                static_cast<float>(p.blue) / 255.0f,
                static_cast<float>(p.alpha) / 255.0f);
        }

        static glm::vec4 ColorToPremultipliedVec4(const Rml::Colourb &c)
        {
            return ColourPremultipliedToVec4(c.ToPremultiplied());
        }

        static glm::mat4 RmlMatrixToGlm(const Rml::Matrix4f &m)
        {
            glm::mat4 out(1.0f);
            std::memcpy(&out, m.data(), sizeof(glm::mat4));
            return out;
        }

        static void TransitionTextureToShaderResource(nri::CommandBuffer *cmd, Texture *tex)
        {
            if (!cmd || !tex || !tex->GetHandle())
                return;

            if (tex->GetCurrentLayout() == nri::Layout::SHADER_RESOURCE)
                return;

            const auto &nri = DeviceManager::GetInstance()->GetCoreInterface();
            nri::TextureBarrierDesc barrier = {};
            barrier.texture = tex->GetHandle();
            barrier.before = { tex->GetCurrentAccess(), tex->GetCurrentLayout(), tex->GetCurrentStages() };
            barrier.after = {
                nri::AccessBits::SHADER_RESOURCE,
                nri::Layout::SHADER_RESOURCE,
                nri::StageBits::FRAGMENT_SHADER
            };
            barrier.mipOffset = 0;
            barrier.mipNum = nri::REMAINING;
            barrier.layerOffset = 0;
            barrier.layerNum = nri::REMAINING;
            barrier.planes = nri::PlaneBits::ALL;

            nri::BarrierDesc barrierDesc = {};
            barrierDesc.textures = &barrier;
            barrierDesc.textureNum = 1;
            nri.CmdBarrier(*cmd, barrierDesc);
            tex->SetCurrentState(barrier.after.layout, barrier.after.access, barrier.after.stages);
        }
    }

    // -------------------------------------------------------------------------
    // RmlUiRenderInterface
    // -------------------------------------------------------------------------
    RmlUiRenderInterface::RmlUiRenderInterface()
    {
        EnsureBuffers(4096, 8192, 256);
    }

    RmlUiRenderInterface::~RmlUiRenderInterface()
    {
        if (Rml::GetRenderInterface() == this)
            Rml::SetRenderInterface(nullptr);

        DestroyAllUniformBuffers();
        m_LayerPool.clear();
        m_SavedLayerRTs.clear();
        m_Geometries.clear();
        m_Textures.clear();
    }

    void RmlUiRenderInterface::ClearCache()
    {
        s_RmlUiPSOCache.clear();
        s_RmlUiBindingSetCache.clear();
        if (s_RmlUiPointSampler)
        {
            if (auto *dm = DeviceManager::GetInstance())
                dm->GetCoreInterface().DestroyDescriptor(s_RmlUiPointSampler);
            s_RmlUiPointSampler = nullptr;
        }
    }

    void RmlUiRenderInterface::DestroyUniformBuffer(FrameBufferSlot &slot)
    {
        auto *dm = DeviceManager::GetInstance();
        if (slot.uniformSRV)
        {
            if (dm)
            {
                dm->GetCoreInterface().DestroyDescriptor(slot.uniformSRV);
            }
            slot.uniformSRV = nullptr;
        }
        if (slot.uniformBuffer)
        {
            if (dm)
            {
                const auto &nri = dm->GetCoreInterface();
                if (slot.uniformMapped)
                {
                    nri.UnmapBuffer(*slot.uniformBuffer);
                    slot.uniformMapped = nullptr;
                }
                nri.DestroyBuffer(slot.uniformBuffer);
            }
            slot.uniformBuffer = nullptr;
        }
        slot.uniformBufferCapacity = 0;
        s_RmlUiBindingSetCache.clear();
    }

    void RmlUiRenderInterface::DestroyAllUniformBuffers()
    {
        for (auto &slot : m_FrameSlots)
        {
            DestroyUniformBuffer(slot);
        }
    }

    void RmlUiRenderInterface::EnsureBuffers(size_t vertexCount, size_t indexCount, size_t uniformCount)
    {
        FrameBufferSlot &slot = m_FrameSlots[m_CurrentSlot];

        if (vertexCount > slot.vertexBufferCapacity)
        {
            const size_t newCap = std::max(vertexCount, slot.vertexBufferCapacity > 0 ? slot.vertexBufferCapacity * 2 : size_t(4096));
            slot.vertexBuffer = VertexBuffer::Create(newCap * sizeof(VertexRmlUi));
            slot.vertexBufferCapacity = newCap;
        }

        if (indexCount > slot.indexBufferCapacity)
        {
            const size_t newCap = std::max(indexCount, slot.indexBufferCapacity > 0 ? slot.indexBufferCapacity * 2 : size_t(8192));
            slot.indexBuffer = IndexBuffer::Create(newCap * sizeof(uint32_t));
            slot.indexBufferCapacity = newCap;
        }

        if (uniformCount > slot.uniformBufferCapacity)
        {
            DestroyUniformBuffer(slot);
            const size_t newCap = std::max(uniformCount, size_t(256));
            const size_t byteSize = newCap * sizeof(RmlDrawUniform);

            auto *dm = DeviceManager::GetInstance();
            nri::Device *device = dm ? dm->GetDevice() : nullptr;
            if (dm && device)
            {
                const auto &nri = dm->GetCoreInterface();
                nri::BufferDesc bufDesc = {};
                bufDesc.size = byteSize;
                bufDesc.usage = nri::BufferUsageBits::SHADER_RESOURCE;
                bufDesc.structureStride = sizeof(RmlDrawUniform);

                nri::Result res = nri.CreateCommittedBuffer(*device, nri::MemoryLocation::HOST_UPLOAD, 1.0f, bufDesc, slot.uniformBuffer);
                if (res == nri::Result::SUCCESS && slot.uniformBuffer)
                {
                    nri.SetDebugName(slot.uniformBuffer, "[RmlUi] DrawUniformBuffer");
                    slot.uniformMapped = static_cast<uint8_t *>(nri.MapBuffer(*slot.uniformBuffer, 0, byteSize));

                    nri::BufferViewDesc viewDesc = {};
                    viewDesc.buffer = slot.uniformBuffer;
                    viewDesc.type = nri::BufferView::STRUCTURED_BUFFER;
                    viewDesc.offset = 0;
                    viewDesc.size = byteSize;
                    viewDesc.structureStride = sizeof(RmlDrawUniform);
                    nri.CreateBufferView(viewDesc, slot.uniformSRV);
                    slot.uniformBufferCapacity = newCap;
                }
            }
        }
    }

    RenderTarget *RmlUiRenderInterface::ResolveLayerTarget(uint32_t layerIndex) const
    {
        if (layerIndex == 0)
            return m_Framebuffer;

        const size_t poolIdx = static_cast<size_t>(layerIndex - 1);
        if (poolIdx < m_LayerPool.size())
            return m_LayerPool[poolIdx].get();

        return m_Framebuffer;
    }

    uint32_t RmlUiRenderInterface::AcquireLayerSlot()
    {
        for (size_t i = 0; i < m_LayerSlotInUse.size(); ++i)
        {
            if (!m_LayerSlotInUse[i])
            {
                m_LayerSlotInUse[i] = true;
                if (m_LayerPool[i]->GetWidth() != m_FramebufferWidth || m_LayerPool[i]->GetHeight() != m_FramebufferHeight)
                {
                    m_LayerPool[i]->Resize(m_FramebufferWidth, m_FramebufferHeight, false);
                }
                return static_cast<uint32_t>(i + 1);
            }
        }

        const size_t idx = m_LayerPool.size();
        m_LayerPool.push_back(CreateRmlOffscreenRT(m_FramebufferWidth, m_FramebufferHeight, "[RmlUi] Layer " + std::to_string(idx)));
        m_LayerSlotInUse.push_back(true);
        return static_cast<uint32_t>(idx + 1);
    }

    Rml::Rectanglei RmlUiRenderInterface::ProjectScissorToFramebuffer(const Rml::Rectanglei &rmlRect) const
    {
        const int32_t fbW = static_cast<int32_t>(std::max(1u, m_FramebufferWidth));
        const int32_t fbH = static_cast<int32_t>(std::max(1u, m_FramebufferHeight));
        const glm::mat4 vp = m_Projection * m_View;
        const glm::vec4 ndc0 = vp * glm::vec4(static_cast<float>(rmlRect.Left()), static_cast<float>(rmlRect.Top()), 0.0f, 1.0f);
        const glm::vec4 ndc1 = vp * glm::vec4(static_cast<float>(rmlRect.Right()), static_cast<float>(rmlRect.Bottom()), 0.0f, 1.0f);

        const float sx0 = (ndc0.x * 0.5f + 0.5f) * static_cast<float>(fbW);
        const float sy0 = (0.5f - ndc0.y * 0.5f) * static_cast<float>(fbH);
        const float sx1 = (ndc1.x * 0.5f + 0.5f) * static_cast<float>(fbW);
        const float sy1 = (0.5f - ndc1.y * 0.5f) * static_cast<float>(fbH);

        const int32_t x0 = std::clamp(static_cast<int32_t>(std::floor(std::min(sx0, sx1))), 0, fbW);
        const int32_t y0 = std::clamp(static_cast<int32_t>(std::floor(std::min(sy0, sy1))), 0, fbH);
        const int32_t x1 = std::clamp(static_cast<int32_t>(std::ceil(std::max(sx0, sx1))), 0, fbW);
        const int32_t y1 = std::clamp(static_cast<int32_t>(std::ceil(std::max(sy0, sy1))), 0, fbH);

        if (x1 <= x0 || y1 <= y0)
            return Rml::Rectanglei::FromCorners({ 0, 0 }, { 0, 0 });

        return Rml::Rectanglei::FromCorners({ x0, y0 }, { x1, y1 });
    }

    uint32_t RmlUiRenderInterface::AppendUniform(const RmlDrawUniform &uniform)
    {
        const uint32_t idx = static_cast<uint32_t>(m_FrameUniforms.size());
        m_FrameUniforms.push_back(uniform);
        return idx;
    }

    uint32_t RmlUiRenderInterface::AppendFullscreenQuadGeometry(
        const glm::vec2 &posMin,
        const glm::vec2 &posMax,
        const glm::vec2 &uvMin,
        const glm::vec2 &uvMax,
        uint32_t &outIndexOffset)
    {
        const uint32_t baseVertex = static_cast<uint32_t>(m_FrameVertices.size());
        outIndexOffset = static_cast<uint32_t>(m_FrameIndices.size());

        const glm::vec4 white(1.0f);
        m_FrameVertices.push_back({ { posMin.x, posMin.y }, { uvMin.x, uvMin.y }, white });
        m_FrameVertices.push_back({ { posMax.x, posMin.y }, { uvMax.x, uvMin.y }, white });
        m_FrameVertices.push_back({ { posMax.x, posMax.y }, { uvMax.x, uvMax.y }, white });
        m_FrameVertices.push_back({ { posMin.x, posMax.y }, { uvMin.x, uvMax.y }, white });

        m_FrameIndices.push_back(baseVertex + 0);
        m_FrameIndices.push_back(baseVertex + 1);
        m_FrameIndices.push_back(baseVertex + 2);
        m_FrameIndices.push_back(baseVertex + 0);
        m_FrameIndices.push_back(baseVertex + 2);
        m_FrameIndices.push_back(baseVertex + 3);
        return 6;
    }

    uint32_t RmlUiRenderInterface::AppendGeometry(const CompiledGeometryData &geom, const RmlDrawUniform &uniform, uint32_t &outIndexOffset)
    {
        const uint32_t baseVertex = static_cast<uint32_t>(m_FrameVertices.size());
        outIndexOffset = static_cast<uint32_t>(m_FrameIndices.size());

        m_FrameVertices.reserve(m_FrameVertices.size() + geom.vertices.size());
        for (const Rml::Vertex &v : geom.vertices)
        {
            VertexRmlUi outV;
            outV.position = glm::vec2(v.position.x, v.position.y);
            outV.texCoord = glm::vec2(v.tex_coord.x, v.tex_coord.y);
            outV.color = glm::vec4(
                static_cast<float>(v.colour.red) / 255.0f,
                static_cast<float>(v.colour.green) / 255.0f,
                static_cast<float>(v.colour.blue) / 255.0f,
                static_cast<float>(v.colour.alpha) / 255.0f);
            m_FrameVertices.push_back(outV);
        }

        m_FrameIndices.reserve(m_FrameIndices.size() + geom.indices.size());
        for (uint32_t idx : geom.indices)
        {
            m_FrameIndices.push_back(baseVertex + idx);
        }

        (void)uniform;
        return static_cast<uint32_t>(geom.indices.size());
    }

    void RmlUiRenderInterface::RecordDraw(
        RmlShaderProgram program,
        RmlPipelineBlend blend,
        RmlStencilMode stencilMode,
        uint8_t stencilRef,
        uint32_t targetLayer,
        uint32_t indexOffset,
        uint32_t indexCount,
        uint32_t drawUniformIndex,
        uint32_t texIndex,
        uint32_t maskTexIndex,
        bool scissorEnabled,
        const Rml::Rectanglei &scissorRect,
        uint32_t flags)
    {
        RmlCommand cmd;
        cmd.type = RmlCommandType::DrawGeometry;
        cmd.program = program;
        cmd.blend = blend;
        cmd.stencilMode = stencilMode;
        cmd.stencilRef = stencilRef;
        cmd.targetLayer = targetLayer;
        cmd.indexOffset = indexOffset;
        cmd.indexCount = indexCount;
        cmd.drawUniformIndex = drawUniformIndex;
        cmd.texIndex = texIndex;
        cmd.maskTexIndex = maskTexIndex;
        cmd.scissorEnabled = scissorEnabled;
        cmd.scissorRect = scissorRect;
        cmd.flags = flags;
        m_FrameCommands.push_back(std::move(cmd));
    }

    void RmlUiRenderInterface::SetSceneBackdropTextures(Texture *sceneColor, Texture *blurredSceneColor)
    {
        m_SceneBackdropTexIndex = (sceneColor && sceneColor->GetHandle()) ? sceneColor->GetBindlessIndex() : 0u;
        m_SceneBackdropBlurredTexIndex = (blurredSceneColor && blurredSceneColor->GetHandle()) ? blurredSceneColor->GetBindlessIndex() : 0u;
    }

    void RmlUiRenderInterface::BeginFrame(nri::CommandBuffer *cmd, RenderTarget *framebuffer, const glm::mat4 &projection, const glm::mat4 &view)
    {
        m_CurrentSlot = (m_CurrentSlot + 1u) % kFrameSlots;
        m_Cmd = cmd;
        m_Framebuffer = framebuffer;
        m_FramebufferWidth = framebuffer ? std::max(1u, framebuffer->GetWidth()) : 1u;
        m_FramebufferHeight = framebuffer ? std::max(1u, framebuffer->GetHeight()) : 1u;
        m_Projection = projection;
        m_View = view;
        m_HasTransform = false;
        m_Transform = glm::mat4(1.0f);
        m_ScissorEnabled = false;
        m_ScissorRect = {};
        m_ClipMaskEnabled = false;
        m_StencilTestRef = 0;
        m_UsedBackdropFilterThisFrame = false;

        m_LayerStack.clear();
        m_LayerStack.push_back(0); // base framebuffer
        std::fill(m_LayerSlotInUse.begin(), m_LayerSlotInUse.end(), false);
        m_SavedLayerRTs.clear();

        m_FrameVertices.clear();
        m_FrameIndices.clear();
        m_FrameUniforms.clear();
        m_FrameCommands.clear();
    }

    void RmlUiRenderInterface::EndFrame()
    {
        m_UsedBackdropFilterLastFrame = m_UsedBackdropFilterThisFrame;
        m_UsedBackdropFilterThisFrame = false;
        m_SceneBackdropTexIndex = 0;
        m_SceneBackdropBlurredTexIndex = 0;

        if (!m_Cmd || !m_Framebuffer || m_FrameCommands.empty())
        {
            m_Cmd = nullptr;
            m_Framebuffer = nullptr;
            return;
        }

        EnsureBuffers(
            std::max<size_t>(1, m_FrameVertices.size()),
            std::max<size_t>(1, m_FrameIndices.size()),
            std::max<size_t>(1, m_FrameUniforms.size()));

        FrameBufferSlot &slot = m_FrameSlots[m_CurrentSlot];
        if (!slot.uniformSRV)
        {
            m_Cmd = nullptr;
            m_Framebuffer = nullptr;
            return;
        }

        static bool s_LoggedFirstDraw = false;
        if (!s_LoggedFirstDraw)
        {
            LOG_INFO("[RmlUi] First EndFrame draw: cmds={}, verts={}, indices={}, uniforms={}, slot={}, fb={}x{}",
                m_FrameCommands.size(), m_FrameVertices.size(), m_FrameIndices.size(), m_FrameUniforms.size(),
                m_CurrentSlot, m_FramebufferWidth, m_FramebufferHeight);
            s_LoggedFirstDraw = true;
        }

        // Ensure newly generated RmlUi font/glyph/image textures are written into the
        // bindless descriptor set before recording draws that sample them.
        BindlessSystem::FlushPendingWrites();

        if (!m_FrameVertices.empty())
            slot.vertexBuffer->SetData(Buffer(m_FrameVertices.data(), m_FrameVertices.size() * sizeof(VertexRmlUi)));
        if (!m_FrameIndices.empty())
            slot.indexBuffer->SetData(Buffer(m_FrameIndices.data(), m_FrameIndices.size() * sizeof(uint32_t)));
        if (!m_FrameUniforms.empty() && slot.uniformMapped)
            std::memcpy(slot.uniformMapped, m_FrameUniforms.data(), m_FrameUniforms.size() * sizeof(RmlDrawUniform));

        auto &nri = DeviceManager::GetInstance()->GetNRI();

        const bool wasBaseRendering = m_Framebuffer->IsRendering();
        RenderTarget *currentRT = wasBaseRendering ? m_Framebuffer : nullptr;
        nri::PipelineLayout *boundLayout = nullptr;
        nri::Pipeline *boundPipeline = nullptr;

        auto bindVertexIndexBuffers = [&]()
        {
            nri::VertexBufferDesc vbDesc = {};
            vbDesc.buffer = slot.vertexBuffer->GetHandle();
            vbDesc.offset = 0;
            vbDesc.stride = sizeof(VertexRmlUi);
            nri.CmdSetVertexBuffers(*m_Cmd, 0, &vbDesc, 1);
            nri.CmdSetIndexBuffer(*m_Cmd, *slot.indexBuffer->GetHandle(), 0, nri::IndexType::UINT32);
        };

        auto switchTarget = [&](RenderTarget *target)
        {
            if (currentRT == target)
                return;

            if (currentRT && currentRT->IsRendering())
            {
                currentRT->EndRendering(m_Cmd);
            }

            currentRT = target;
            boundLayout = nullptr;
            boundPipeline = nullptr;

            if (currentRT && !currentRT->IsRendering())
            {
                currentRT->BeginRendering(m_Cmd, false, false);
            }
        };

        auto computeScissor = [&](RenderTarget *target, bool enabled, const Rml::Rectanglei &rect, bool useLayerSpace) -> nri::Rect
        {
            const int32_t fbW = static_cast<int32_t>(std::max(1u, target->GetWidth()));
            const int32_t fbH = static_cast<int32_t>(std::max(1u, target->GetHeight()));
            if (!enabled)
            {
                return { 0, 0, static_cast<nri::Dim_t>(fbW), static_cast<nri::Dim_t>(fbH) };
            }

            if (useLayerSpace)
            {
                const int32_t x0 = std::clamp(rect.Left(), 0, fbW);
                const int32_t y0 = std::clamp(rect.Top(), 0, fbH);
                const int32_t x1 = std::clamp(rect.Right(), 0, fbW);
                const int32_t y1 = std::clamp(rect.Bottom(), 0, fbH);
                if (x1 <= x0 || y1 <= y0)
                    return { 0, 0, 0, 0 };
                return { static_cast<int16_t>(x0), static_cast<int16_t>(y0), static_cast<nri::Dim_t>(x1 - x0), static_cast<nri::Dim_t>(y1 - y0) };
            }

            const glm::mat4 vp = m_Projection * m_View;
            const glm::vec4 ndc0 = vp * glm::vec4(static_cast<float>(rect.Left()), static_cast<float>(rect.Top()), 0.0f, 1.0f);
            const glm::vec4 ndc1 = vp * glm::vec4(static_cast<float>(rect.Right()), static_cast<float>(rect.Bottom()), 0.0f, 1.0f);

            const float sx0 = (ndc0.x * 0.5f + 0.5f) * static_cast<float>(fbW);
            const float sy0 = (0.5f - ndc0.y * 0.5f) * static_cast<float>(fbH);
            const float sx1 = (ndc1.x * 0.5f + 0.5f) * static_cast<float>(fbW);
            const float sy1 = (0.5f - ndc1.y * 0.5f) * static_cast<float>(fbH);

            const int32_t x0 = std::clamp(static_cast<int32_t>(std::floor(std::min(sx0, sx1))), 0, fbW);
            const int32_t y0 = std::clamp(static_cast<int32_t>(std::floor(std::min(sy0, sy1))), 0, fbH);
            const int32_t x1 = std::clamp(static_cast<int32_t>(std::ceil(std::max(sx0, sx1))), 0, fbW);
            const int32_t y1 = std::clamp(static_cast<int32_t>(std::ceil(std::max(sy0, sy1))), 0, fbH);

            if (x1 <= x0 || y1 <= y0)
                return { 0, 0, 0, 0 };

            return { static_cast<int16_t>(x0), static_cast<int16_t>(y0), static_cast<nri::Dim_t>(x1 - x0), static_cast<nri::Dim_t>(y1 - y0) };
        };

        for (const RmlCommand &cmd : m_FrameCommands)
        {
            if (cmd.type == RmlCommandType::ClearLayer)
            {
                RenderTarget *target = ResolveLayerTarget(cmd.targetLayer);
                if (!target)
                    continue;

                switchTarget(target);
                if (cmd.clearColor)
                {
                    target->ClearColorAttachmentFloat(m_Cmd, 0, glm::vec4(0.0f));
                }
                if (cmd.clearStencil && target->HasDepthAttachment())
                {
                    target->ClearDepthAttachment(m_Cmd, 1.0f, cmd.clearStencilValue);
                }
                continue;
            }

            if (cmd.type == RmlCommandType::CopyLayerToTarget)
            {
                RenderTarget *srcRT = ResolveLayerTarget(cmd.copySrcLayer);
                RenderTarget *dstRT = cmd.copyDstRT.get();
                if (!srcRT || !dstRT)
                    continue;

                if (currentRT && currentRT->IsRendering())
                {
                    currentRT->EndRendering(m_Cmd);
                    currentRT = nullptr;
                    boundLayout = nullptr;
                    boundPipeline = nullptr;
                }

                Ref<Texture> srcTex = srcRT->GetColorAttachment(0);
                if (!srcTex || !srcTex->GetHandle())
                    continue;

                TransitionTextureToShaderResource(m_Cmd, srcTex.get());
                switchTarget(dstRT);
                dstRT->ClearColorAttachmentFloat(m_Cmd, 0, glm::vec4(0.0f));

                const uint32_t dstW = std::max(1u, dstRT->GetWidth());
                const uint32_t dstH = std::max(1u, dstRT->GetHeight());
                const nri::Rect fullRect = { 0, 0, static_cast<nri::Dim_t>(dstW), static_cast<nri::Dim_t>(dstH) };
                nri.CmdSetScissors(*m_Cmd, &fullRect, 1);

                Ref<GraphicsPipeline> gp = GetRmlUiPipelineForFB(dstRT, RmlShaderProgram::Passthrough, RmlPipelineBlend::Replace, RmlStencilMode::Off);
                Ref<BindingSet> bindingSet = GetRmlUiBindingSet(gp->GetPipelineLayout(), slot.uniformSRV);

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
                bindVertexIndexBuffers();

                RmlPushConstants pc = {};
                pc.drawIndex = cmd.drawUniformIndex;
                pc.texIndex = srcTex->GetBindlessIndex();
                nri::SetRootConstantsDesc rcDesc = {};
                rcDesc.rootConstantIndex = 0;
                rcDesc.data = &pc;
                rcDesc.size = sizeof(pc);
                nri.CmdSetRootConstants(*m_Cmd, rcDesc);

                nri::DrawIndexedDesc drawDesc = {};
                drawDesc.indexNum = cmd.indexCount;
                drawDesc.instanceNum = 1;
                drawDesc.baseIndex = cmd.indexOffset;
                nri.CmdDrawIndexed(*m_Cmd, drawDesc);

                dstRT->EndRendering(m_Cmd);
                currentRT = nullptr;
                boundLayout = nullptr;
                boundPipeline = nullptr;
                continue;
            }

            // DrawGeometry
            if (cmd.indexCount == 0)
                continue;

            RenderTarget *target = ResolveLayerTarget(cmd.targetLayer);
            if (!target)
                continue;

            const bool isLayerSpacePass =
                (cmd.program == RmlShaderProgram::Passthrough ||
                 cmd.program == RmlShaderProgram::ColorMatrix ||
                 cmd.program == RmlShaderProgram::Blur ||
                 cmd.program == RmlShaderProgram::DropShadow ||
                 cmd.program == RmlShaderProgram::BlendMask);

            // If sampling an offscreen layer color attachment, make sure its RT is ended & transitioned to SHADER_RESOURCE
            if (currentRT && currentRT->IsRendering() && currentRT != target)
            {
                currentRT->EndRendering(m_Cmd);
                currentRT = nullptr;
                boundLayout = nullptr;
                boundPipeline = nullptr;
            }

            switchTarget(target);

            const nri::Rect scissor = computeScissor(target, cmd.scissorEnabled, cmd.scissorRect, isLayerSpacePass);
            if (scissor.width == 0 || scissor.height == 0)
                continue;

            Ref<GraphicsPipeline> gp = GetRmlUiPipelineForFB(target, cmd.program, cmd.blend, cmd.stencilMode);
            if (!gp || !gp->GetHandle())
                continue;

            if (boundLayout != gp->GetPipelineLayout())
            {
                boundLayout = gp->GetPipelineLayout();
                nri.CmdSetPipelineLayout(*m_Cmd, nri::BindPoint::GRAPHICS, *boundLayout);

                Ref<BindingSet> bindingSet = GetRmlUiBindingSet(boundLayout, slot.uniformSRV);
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

                bindVertexIndexBuffers();
            }

            if (boundPipeline != gp->GetHandle())
            {
                boundPipeline = gp->GetHandle();
                nri.CmdSetPipeline(*m_Cmd, *boundPipeline);
            }

            if (cmd.stencilMode != RmlStencilMode::Off && HasStencilFormat(target->GetDepthFormat()))
            {
                nri.CmdSetStencilReference(*m_Cmd, cmd.stencilRef, cmd.stencilRef);
            }

            nri.CmdSetScissors(*m_Cmd, &scissor, 1);

            RmlPushConstants pc = {};
            pc.drawIndex = cmd.drawUniformIndex;
            pc.texIndex = cmd.texIndex;
            pc.maskTexIndex = cmd.maskTexIndex;
            pc.flags = cmd.flags;
            nri::SetRootConstantsDesc rcDesc = {};
            rcDesc.rootConstantIndex = 0;
            rcDesc.data = &pc;
            rcDesc.size = sizeof(pc);
            nri.CmdSetRootConstants(*m_Cmd, rcDesc);

            nri::DrawIndexedDesc drawDesc = {};
            drawDesc.indexNum = cmd.indexCount;
            drawDesc.instanceNum = 1;
            drawDesc.baseIndex = cmd.indexOffset;
            nri.CmdDrawIndexed(*m_Cmd, drawDesc);
        }

        // Restore full scissor on active target and restore base framebuffer rendering state
        if (wasBaseRendering)
        {
            switchTarget(m_Framebuffer);
            const nri::Rect fullScissor = { 0, 0, static_cast<nri::Dim_t>(m_FramebufferWidth), static_cast<nri::Dim_t>(m_FramebufferHeight) };
            nri.CmdSetScissors(*m_Cmd, &fullScissor, 1);
        }
        else if (currentRT && currentRT->IsRendering())
        {
            const nri::Rect fullScissor = { 0, 0, static_cast<nri::Dim_t>(currentRT->GetWidth()), static_cast<nri::Dim_t>(currentRT->GetHeight()) };
            nri.CmdSetScissors(*m_Cmd, &fullScissor, 1);
            currentRT->EndRendering(m_Cmd);
        }

        m_Cmd = nullptr;
        m_Framebuffer = nullptr;
    }

    Rml::CompiledGeometryHandle RmlUiRenderInterface::CompileGeometry(Rml::Span<const Rml::Vertex> vertices, Rml::Span<const int> indices)
    {
        if (vertices.empty() || indices.empty())
            return 0;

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
            return;

        const CompiledGeometryData &geom = it->second;
        if (geom.vertices.empty() || geom.indices.empty())
            return;

        uint32_t texIndex = Renderer::GetWhiteTexture() ? Renderer::GetWhiteTexture()->GetBindlessIndex() : 0;
        bool hasTexture = false;
        if (texture != 0)
        {
            if (auto texIt = m_Textures.find(texture); texIt != m_Textures.end() && texIt->second && texIt->second->GetHandle())
            {
                texIndex = texIt->second->GetBindlessIndex();
                hasTexture = true;
            }
        }

        RmlDrawUniform uniform;
        uniform.transform = m_HasTransform ? (m_Projection * m_View * m_Transform) : (m_Projection * m_View);
        const float tx = m_HasTransform ? translation.x : std::round(translation.x);
        const float ty = m_HasTransform ? translation.y : std::round(translation.y);
        const uint32_t drawFlags = m_HasTransform ? 0u : 1u;
        uniform.translateAndParams = glm::vec4(tx, ty, 0.0f, 0.0f);

        uint32_t indexOffset = 0;
        const uint32_t indexCount = AppendGeometry(geom, uniform, indexOffset);
        const uint32_t uniformIdx = AppendUniform(uniform);
        const uint32_t targetLayer = m_LayerStack.empty() ? 0u : m_LayerStack.back();

        RecordDraw(
            hasTexture ? RmlShaderProgram::Texture : RmlShaderProgram::Color,
            RmlPipelineBlend::PremultipliedAlpha,
            m_ClipMaskEnabled ? RmlStencilMode::TestEqual : RmlStencilMode::Off,
            m_StencilTestRef,
            targetLayer,
            indexOffset,
            indexCount,
            uniformIdx,
            texIndex,
            0,
            m_ScissorEnabled,
            m_ScissorRect,
            drawFlags);
    }

    void RmlUiRenderInterface::ReleaseGeometry(Rml::CompiledGeometryHandle geometry)
    {
        m_Geometries.erase(geometry);
    }

    Rml::TextureHandle RmlUiRenderInterface::LoadTexture(Rml::Vector2i &texture_dimensions, const Rml::String &source)
    {
        Rml::FileInterface *fileInterface = Rml::GetFileInterface();
        if (!fileInterface)
            return 0;

        Rml::FileHandle fh = fileInterface->Open(source);
        if (!fh)
            return 0;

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
            return 0;

        int width = 0;
        int height = 0;
        int channels = 0;
        stbi_uc *pixels = stbi_load_from_memory(encoded.data(), static_cast<int>(bytesRead), &width, &height, &channels, 4);
        if (!pixels || width <= 0 || height <= 0)
        {
            if (pixels)
                stbi_image_free(pixels);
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
            return 0;

        TextureCreateInfo createInfo = {};
        createInfo.width = static_cast<uint32_t>(source_dimensions.x);
        createInfo.height = static_cast<uint32_t>(source_dimensions.y);
        createInfo.mipLevels = 1;
        createInfo.format = nri::Format::RGBA8_UNORM;
        createInfo.initialAccess = nri::AccessBits::NONE;
        createInfo.initialLayout = nri::Layout::UNDEFINED;
        createInfo.initialStages = nri::StageBits::NONE;
        createInfo.keepInitialState = false;
        createInfo.bindless = true;
        createInfo.samplerLinearFiltering = true;

        Ref<Texture> tex = Texture::Create(createInfo, "[RmlUi] Texture");
        if (!tex)
            return 0;

        const uint32_t rowPitch = createInfo.width * 4u;
        const uint32_t slicePitch = rowPitch * createInfo.height;
        if (!tex->UploadRawData(source.data(), rowPitch, slicePitch, 0, 0))
            return 0;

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

    void RmlUiRenderInterface::EnableClipMask(bool enable)
    {
        m_ClipMaskEnabled = enable;
    }

    void RmlUiRenderInterface::RenderToClipMask(Rml::ClipMaskOperation operation, Rml::CompiledGeometryHandle geometry, Rml::Vector2f translation)
    {
        auto it = m_Geometries.find(geometry);
        if (it == m_Geometries.end())
            return;

        const CompiledGeometryData &geom = it->second;
        if (geom.vertices.empty() || geom.indices.empty())
            return;

        const uint32_t targetLayer = m_LayerStack.empty() ? 0u : m_LayerStack.back();

        RmlStencilMode stencilMode = RmlStencilMode::WriteReplace;
        uint8_t stencilRef = 1;

        switch (operation)
        {
        case Rml::ClipMaskOperation::Set:
        {
            RmlCommand clearCmd;
            clearCmd.type = RmlCommandType::ClearLayer;
            clearCmd.targetLayer = targetLayer;
            clearCmd.clearColor = false;
            clearCmd.clearStencil = true;
            clearCmd.clearStencilValue = 0;
            m_FrameCommands.push_back(std::move(clearCmd));

            stencilMode = RmlStencilMode::WriteReplace;
            stencilRef = 1;
            m_StencilTestRef = 1;
            break;
        }
        case Rml::ClipMaskOperation::SetInverse:
        {
            RmlCommand clearCmd;
            clearCmd.type = RmlCommandType::ClearLayer;
            clearCmd.targetLayer = targetLayer;
            clearCmd.clearColor = false;
            clearCmd.clearStencil = true;
            clearCmd.clearStencilValue = 1;
            m_FrameCommands.push_back(std::move(clearCmd));

            stencilMode = RmlStencilMode::WriteReplace;
            stencilRef = 0;
            m_StencilTestRef = 1;
            break;
        }
        case Rml::ClipMaskOperation::Intersect:
        {
            stencilMode = RmlStencilMode::WriteIncr;
            stencilRef = m_StencilTestRef;
            m_StencilTestRef = static_cast<uint8_t>(std::min<int>(255, static_cast<int>(m_StencilTestRef) + 1));
            break;
        }
        }

        RmlDrawUniform uniform;
        uniform.transform = m_HasTransform ? (m_Projection * m_View * m_Transform) : (m_Projection * m_View);
        uniform.translateAndParams = glm::vec4(translation.x, translation.y, 0.0f, 0.0f);

        uint32_t indexOffset = 0;
        const uint32_t indexCount = AppendGeometry(geom, uniform, indexOffset);
        const uint32_t uniformIdx = AppendUniform(uniform);

        RecordDraw(
            RmlShaderProgram::ClipMask,
            RmlPipelineBlend::None,
            stencilMode,
            stencilRef,
            targetLayer,
            indexOffset,
            indexCount,
            uniformIdx,
            0,
            0,
            m_ScissorEnabled,
            m_ScissorRect);
    }

    void RmlUiRenderInterface::SetTransform(const Rml::Matrix4f *transform)
    {
        if (transform)
        {
            m_HasTransform = true;
            m_Transform = RmlMatrixToGlm(*transform);
        }
        else
        {
            m_HasTransform = false;
            m_Transform = glm::mat4(1.0f);
        }
    }

    Rml::LayerHandle RmlUiRenderInterface::PushLayer()
    {
        const uint32_t layerSlot = AcquireLayerSlot();
        m_LayerStack.push_back(layerSlot);

        RmlCommand clearCmd;
        clearCmd.type = RmlCommandType::ClearLayer;
        clearCmd.targetLayer = layerSlot;
        clearCmd.clearColor = true;
        clearCmd.clearStencil = true;
        clearCmd.clearStencilValue = 0;
        m_FrameCommands.push_back(std::move(clearCmd));

        return static_cast<Rml::LayerHandle>(layerSlot);
    }

    void RmlUiRenderInterface::PopLayer()
    {
        if (m_LayerStack.size() <= 1)
            return;

        const uint32_t poppedSlot = m_LayerStack.back();
        m_LayerStack.pop_back();
        if (poppedSlot > 0)
        {
            const size_t poolIdx = static_cast<size_t>(poppedSlot - 1);
            if (poolIdx < m_LayerSlotInUse.size())
            {
                m_LayerSlotInUse[poolIdx] = false;
            }
        }
    }

    void RmlUiRenderInterface::RenderBlurPass(
        float sigma,
        uint32_t srcTexIndex,
        uint32_t dstLayerSlot,
        const Rml::Rectanglei &scissorRect,
        bool useScissor)
    {
        const float w = static_cast<float>(m_FramebufferWidth);
        const float h = static_cast<float>(m_FramebufferHeight);
        const glm::mat4 layerOrtho = glm::ortho(0.0f, w, h, 0.0f);

        const float clampedSigma = std::clamp(sigma, 0.5f, 24.0f);
        const float stepScale = std::max(1.0f, clampedSigma / 1.5f);

        float weights[4] = {};
        float weightSum = 0.0f;
        for (int i = 0; i < 4; ++i)
        {
            const float x = static_cast<float>(i) * stepScale;
            weights[i] = std::exp(-0.5f * (x * x) / (clampedSigma * clampedSigma));
            weightSum += (i == 0) ? weights[i] : (2.0f * weights[i]);
        }
        if (weightSum > 0.0f)
        {
            for (float &wt : weights)
                wt /= weightSum;
        }

        const glm::vec2 tcMin = useScissor
            ? glm::vec2(static_cast<float>(scissorRect.Left()) / w, static_cast<float>(scissorRect.Top()) / h)
            : glm::vec2(0.0f, 0.0f);
        const glm::vec2 tcMax = useScissor
            ? glm::vec2(static_cast<float>(scissorRect.Right()) / w, static_cast<float>(scissorRect.Bottom()) / h)
            : glm::vec2(1.0f, 1.0f);
        const glm::vec2 pMin = useScissor
            ? glm::vec2(static_cast<float>(scissorRect.Left()), static_cast<float>(scissorRect.Top()))
            : glm::vec2(0.0f, 0.0f);
        const glm::vec2 pMax = useScissor
            ? glm::vec2(static_cast<float>(scissorRect.Right()), static_cast<float>(scissorRect.Bottom()))
            : glm::vec2(w, h);

        const uint32_t tempSlot = AcquireLayerSlot();
        RenderTarget *tempRT = ResolveLayerTarget(tempSlot);
        const uint32_t tempTexIdx = (tempRT && tempRT->GetColorAttachment(0)) ? tempRT->GetColorAttachment(0)->GetBindlessIndex() : srcTexIndex;

        {
            RmlCommand clearCmd;
            clearCmd.type = RmlCommandType::ClearLayer;
            clearCmd.targetLayer = tempSlot;
            clearCmd.clearColor = true;
            clearCmd.clearStencil = false;
            m_FrameCommands.push_back(std::move(clearCmd));
        }

        // Horizontal blur: srcTex -> tempSlot
        {
            RmlDrawUniform u;
            u.transform = layerOrtho;
            u.translateAndParams = glm::vec4(0.0f, 0.0f, stepScale / w, 0.0f);
            u.clipOrColor0 = glm::vec4(tcMin.x, tcMin.y, tcMax.x, tcMax.y);
            u.colorParam = glm::vec4(weights[0], weights[1], weights[2], weights[3]);

            uint32_t idxOff = 0;
            const uint32_t idxCnt = AppendFullscreenQuadGeometry(pMin, pMax, tcMin, tcMax, idxOff);
            const uint32_t uIdx = AppendUniform(u);
            RecordDraw(RmlShaderProgram::Blur, RmlPipelineBlend::Replace, RmlStencilMode::Off, 0, tempSlot, idxOff, idxCnt, uIdx, srcTexIndex, 0, useScissor, scissorRect);
        }

        // Vertical blur: tempSlot -> dstLayerSlot
        {
            RmlDrawUniform u;
            u.transform = layerOrtho;
            u.translateAndParams = glm::vec4(0.0f, 0.0f, 0.0f, stepScale / h);
            u.clipOrColor0 = glm::vec4(tcMin.x, tcMin.y, tcMax.x, tcMax.y);
            u.colorParam = glm::vec4(weights[0], weights[1], weights[2], weights[3]);

            uint32_t idxOff = 0;
            const uint32_t idxCnt = AppendFullscreenQuadGeometry(pMin, pMax, tcMin, tcMax, idxOff);
            const uint32_t uIdx = AppendUniform(u);
            RecordDraw(RmlShaderProgram::Blur, RmlPipelineBlend::Replace, RmlStencilMode::Off, 0, dstLayerSlot, idxOff, idxCnt, uIdx, tempTexIdx, 0, useScissor, scissorRect);
        }

        const size_t poolIdx = static_cast<size_t>(tempSlot - 1);
        if (poolIdx < m_LayerSlotInUse.size())
            m_LayerSlotInUse[poolIdx] = false;
    }

    void RmlUiRenderInterface::CompositeLayers(
        Rml::LayerHandle source,
        Rml::LayerHandle destination,
        Rml::BlendMode blend_mode,
        Rml::Span<const Rml::CompiledFilterHandle> filters)
    {
        const uint32_t srcSlot = static_cast<uint32_t>(source);
        const uint32_t dstSlot = static_cast<uint32_t>(destination);
        RenderTarget *srcRT = ResolveLayerTarget(srcSlot);
        if (!srcRT || !srcRT->GetColorAttachment(0))
            return;

        const float w = static_cast<float>(m_FramebufferWidth);
        const float h = static_cast<float>(m_FramebufferHeight);
        const glm::mat4 layerOrtho = glm::ortho(0.0f, w, h, 0.0f);

        const RmlPipelineBlend finalBlend = (blend_mode == Rml::BlendMode::Replace)
            ? RmlPipelineBlend::Replace
            : RmlPipelineBlend::PremultipliedAlpha;

        uint32_t currentSrcSlot = srcSlot;
        std::vector<uint32_t> tempSlots;

        auto releaseTemps = [&]()
        {
            for (uint32_t slot : tempSlots)
            {
                if (slot > 0 && static_cast<size_t>(slot - 1) < m_LayerSlotInUse.size())
                    m_LayerSlotInUse[slot - 1] = false;
            }
        };

        auto getSlotTexIndex = [&](uint32_t slot) -> uint32_t
        {
            RenderTarget *rt = ResolveLayerTarget(slot);
            return (rt && rt->GetColorAttachment(0)) ? rt->GetColorAttachment(0)->GetBindlessIndex() : 0u;
        };

        // Never read and write the exact same layer simultaneously
        size_t firstFilterIndex = 0;
        if (currentSrcSlot == dstSlot && !filters.empty())
        {
            if (currentSrcSlot == 0 && dstSlot == 0)
                m_UsedBackdropFilterThisFrame = true;

            const uint32_t copySlot = AcquireLayerSlot();
            tempSlots.push_back(copySlot);

            RmlCommand clearCmd;
            clearCmd.type = RmlCommandType::ClearLayer;
            clearCmd.targetLayer = copySlot;
            clearCmd.clearColor = true;
            m_FrameCommands.push_back(std::move(clearCmd));

            const auto *firstFilter = reinterpret_cast<const CompiledFilter *>(filters[0]);
            const bool canUsePreBlurredBackdrop =
                currentSrcSlot == 0 &&
                m_SceneBackdropBlurredTexIndex != 0 &&
                firstFilter &&
                firstFilter->type == FilterType::Blur &&
                firstFilter->sigma >= 3.0f;

            if (canUsePreBlurredBackdrop)
            {
                RmlDrawUniform uBg;
                uBg.transform = layerOrtho;
                uBg.clipOrColor0.x = 1.0f;
                uint32_t bgIdxOff = 0;
                const uint32_t bgIdxCnt = AppendFullscreenQuadGeometry({ 0.0f, 0.0f }, { w, h }, { 0.0f, 0.0f }, { 1.0f, 1.0f }, bgIdxOff);
                const uint32_t bgUIdx = AppendUniform(uBg);
                RecordDraw(RmlShaderProgram::Passthrough, RmlPipelineBlend::Replace, RmlStencilMode::Off, 0, copySlot, bgIdxOff, bgIdxCnt, bgUIdx, m_SceneBackdropBlurredTexIndex);

                RmlDrawUniform uUi;
                uUi.transform = layerOrtho;
                uUi.clipOrColor0.x = 1.0f;
                uint32_t uiIdxOff = 0;
                const uint32_t uiIdxCnt = AppendFullscreenQuadGeometry({ 0.0f, 0.0f }, { w, h }, { 0.0f, 0.0f }, { 1.0f, 1.0f }, uiIdxOff);
                const uint32_t uiUIdx = AppendUniform(uUi);
                RecordDraw(RmlShaderProgram::Passthrough, RmlPipelineBlend::PremultipliedAlpha, RmlStencilMode::Off, 0, copySlot, uiIdxOff, uiIdxCnt, uiUIdx, getSlotTexIndex(currentSrcSlot));

                if (firstFilter->sigma <= 10.0f)
                    firstFilterIndex = 1;
            }
            else if (currentSrcSlot == 0 && m_SceneBackdropTexIndex != 0)
            {
                RmlDrawUniform uBg;
                uBg.transform = layerOrtho;
                uBg.clipOrColor0.x = 1.0f;
                uint32_t bgIdxOff = 0;
                const uint32_t bgIdxCnt = AppendFullscreenQuadGeometry({ 0.0f, 0.0f }, { w, h }, { 0.0f, 0.0f }, { 1.0f, 1.0f }, bgIdxOff);
                const uint32_t bgUIdx = AppendUniform(uBg);
                RecordDraw(RmlShaderProgram::Passthrough, RmlPipelineBlend::Replace, RmlStencilMode::Off, 0, copySlot, bgIdxOff, bgIdxCnt, bgUIdx, m_SceneBackdropTexIndex);

                RmlDrawUniform uUi;
                uUi.transform = layerOrtho;
                uUi.clipOrColor0.x = 1.0f;
                uint32_t uiIdxOff = 0;
                const uint32_t uiIdxCnt = AppendFullscreenQuadGeometry({ 0.0f, 0.0f }, { w, h }, { 0.0f, 0.0f }, { 1.0f, 1.0f }, uiIdxOff);
                const uint32_t uiUIdx = AppendUniform(uUi);
                RecordDraw(RmlShaderProgram::Passthrough, RmlPipelineBlend::PremultipliedAlpha, RmlStencilMode::Off, 0, copySlot, uiIdxOff, uiIdxCnt, uiUIdx, getSlotTexIndex(currentSrcSlot));
            }
            else
            {
                RmlDrawUniform u;
                u.transform = layerOrtho;
                u.clipOrColor0.x = 1.0f;
                uint32_t idxOff = 0;
                const uint32_t idxCnt = AppendFullscreenQuadGeometry({ 0.0f, 0.0f }, { w, h }, { 0.0f, 0.0f }, { 1.0f, 1.0f }, idxOff);
                const uint32_t uIdx = AppendUniform(u);
                RecordDraw(RmlShaderProgram::Passthrough, RmlPipelineBlend::Replace, RmlStencilMode::Off, 0, copySlot, idxOff, idxCnt, uIdx, getSlotTexIndex(currentSrcSlot));
            }
            currentSrcSlot = copySlot;
        }

        const Rml::Rectanglei fbScissor = m_ScissorEnabled ? ProjectScissorToFramebuffer(m_ScissorRect) : Rml::Rectanglei::FromCorners({ 0, 0 }, { static_cast<int>(m_FramebufferWidth), static_cast<int>(m_FramebufferHeight) });
        const bool hasFbScissor = m_ScissorEnabled && fbScissor.Width() > 0 && fbScissor.Height() > 0;

        for (size_t i = firstFilterIndex; i < filters.size(); ++i)
        {
            const auto *filter = reinterpret_cast<const CompiledFilter *>(filters[i]);
            if (!filter || filter->type == FilterType::Invalid)
                continue;

            const uint32_t outSlot = AcquireLayerSlot();
            tempSlots.push_back(outSlot);

            {
                RmlCommand clearCmd;
                clearCmd.type = RmlCommandType::ClearLayer;
                clearCmd.targetLayer = outSlot;
                clearCmd.clearColor = true;
                m_FrameCommands.push_back(std::move(clearCmd));
            }

            const uint32_t inTexIdx = getSlotTexIndex(currentSrcSlot);

            switch (filter->type)
            {
            case FilterType::Passthrough:
            {
                RmlDrawUniform u;
                u.transform = layerOrtho;
                u.clipOrColor0.x = filter->blendFactor;
                uint32_t idxOff = 0;
                const uint32_t idxCnt = AppendFullscreenQuadGeometry({ 0.0f, 0.0f }, { w, h }, { 0.0f, 0.0f }, { 1.0f, 1.0f }, idxOff);
                const uint32_t uIdx = AppendUniform(u);
                RecordDraw(RmlShaderProgram::Passthrough, RmlPipelineBlend::Replace, RmlStencilMode::Off, 0, outSlot, idxOff, idxCnt, uIdx, inTexIdx, 0, hasFbScissor, fbScissor);
                break;
            }
            case FilterType::Blur:
            {
                RenderBlurPass(filter->sigma, inTexIdx, outSlot, fbScissor, hasFbScissor);
                break;
            }
            case FilterType::DropShadow:
            {
                uint32_t shadowSrcTex = inTexIdx;
                if (filter->sigma > 0.25f)
                {
                    const uint32_t blurredSlot = AcquireLayerSlot();
                    tempSlots.push_back(blurredSlot);
                    RmlCommand clearBlur;
                    clearBlur.type = RmlCommandType::ClearLayer;
                    clearBlur.targetLayer = blurredSlot;
                    clearBlur.clearColor = true;
                    m_FrameCommands.push_back(std::move(clearBlur));

                    RenderBlurPass(filter->sigma, inTexIdx, blurredSlot, fbScissor, hasFbScissor);
                    shadowSrcTex = getSlotTexIndex(blurredSlot);
                }

                // Draw tinted shadow shifted by filter->offset
                {
                    RmlDrawUniform u;
                    u.transform = layerOrtho;
                    u.translateAndParams = glm::vec4(filter->offset.x, filter->offset.y, 0.0f, 0.0f);
                    u.clipOrColor0 = hasFbScissor
                        ? glm::vec4(static_cast<float>(fbScissor.Left()) / w, static_cast<float>(fbScissor.Top()) / h, static_cast<float>(fbScissor.Right()) / w, static_cast<float>(fbScissor.Bottom()) / h)
                        : glm::vec4(0.0f, 0.0f, 1.0f, 1.0f);
                    u.colorParam = filter->color;
                    uint32_t idxOff = 0;
                    const uint32_t idxCnt = AppendFullscreenQuadGeometry({ 0.0f, 0.0f }, { w, h }, { 0.0f, 0.0f }, { 1.0f, 1.0f }, idxOff);
                    const uint32_t uIdx = AppendUniform(u);
                    RecordDraw(RmlShaderProgram::DropShadow, RmlPipelineBlend::Replace, RmlStencilMode::Off, 0, outSlot, idxOff, idxCnt, uIdx, shadowSrcTex, 0, hasFbScissor, fbScissor);
                }

                // Composite original foreground over shadow
                {
                    RmlDrawUniform u;
                    u.transform = layerOrtho;
                    u.clipOrColor0.x = 1.0f;
                    uint32_t idxOff = 0;
                    const uint32_t idxCnt = AppendFullscreenQuadGeometry({ 0.0f, 0.0f }, { w, h }, { 0.0f, 0.0f }, { 1.0f, 1.0f }, idxOff);
                    const uint32_t uIdx = AppendUniform(u);
                    RecordDraw(RmlShaderProgram::Passthrough, RmlPipelineBlend::PremultipliedAlpha, RmlStencilMode::Off, 0, outSlot, idxOff, idxCnt, uIdx, inTexIdx, 0, hasFbScissor, fbScissor);
                }
                break;
            }
            case FilterType::ColorMatrix:
            {
                RmlDrawUniform u;
                u.transform = layerOrtho;
                u.colorMatrix = filter->colorMatrix;
                uint32_t idxOff = 0;
                const uint32_t idxCnt = AppendFullscreenQuadGeometry({ 0.0f, 0.0f }, { w, h }, { 0.0f, 0.0f }, { 1.0f, 1.0f }, idxOff);
                const uint32_t uIdx = AppendUniform(u);
                RecordDraw(RmlShaderProgram::ColorMatrix, RmlPipelineBlend::Replace, RmlStencilMode::Off, 0, outSlot, idxOff, idxCnt, uIdx, inTexIdx, 0, hasFbScissor, fbScissor);
                break;
            }
            case FilterType::MaskImage:
            {
                RmlDrawUniform u;
                u.transform = layerOrtho;
                uint32_t idxOff = 0;
                const uint32_t idxCnt = AppendFullscreenQuadGeometry({ 0.0f, 0.0f }, { w, h }, { 0.0f, 0.0f }, { 1.0f, 1.0f }, idxOff);
                const uint32_t uIdx = AppendUniform(u);
                RecordDraw(RmlShaderProgram::BlendMask, RmlPipelineBlend::Replace, RmlStencilMode::Off, 0, outSlot, idxOff, idxCnt, uIdx, inTexIdx, filter->maskTexIndex, hasFbScissor, fbScissor);
                break;
            }
            default:
                break;
            }

            currentSrcSlot = outSlot;
        }

        // Final composite onto destination layer
        {
            RmlDrawUniform u;
            u.transform = layerOrtho;
            u.clipOrColor0.x = 1.0f;
            uint32_t idxOff = 0;
            const uint32_t idxCnt = AppendFullscreenQuadGeometry({ 0.0f, 0.0f }, { w, h }, { 0.0f, 0.0f }, { 1.0f, 1.0f }, idxOff);
            const uint32_t uIdx = AppendUniform(u);
            RecordDraw(RmlShaderProgram::Passthrough, finalBlend, RmlStencilMode::Off, 0, dstSlot, idxOff, idxCnt, uIdx, getSlotTexIndex(currentSrcSlot), 0, hasFbScissor, fbScissor);
        }

        releaseTemps();
    }

    Rml::TextureHandle RmlUiRenderInterface::SaveLayerAsTexture()
    {
        const uint32_t srcSlot = m_LayerStack.empty() ? 0u : m_LayerStack.back();
        const Rml::Rectanglei projected = m_ScissorEnabled
            ? ProjectScissorToFramebuffer(m_ScissorRect)
            : Rml::Rectanglei::FromCorners({ 0, 0 }, { static_cast<int>(m_FramebufferWidth), static_cast<int>(m_FramebufferHeight) });
        const int32_t x0 = projected.Left();
        const int32_t y0 = projected.Top();
        const int32_t x1 = projected.Right();
        const int32_t y1 = projected.Bottom();

        const uint32_t copyW = static_cast<uint32_t>(std::max(1, x1 - x0));
        const uint32_t copyH = static_cast<uint32_t>(std::max(1, y1 - y0));

        Ref<RenderTarget> dstRT = CreateRmlOffscreenRT(copyW, copyH, "[RmlUi] SavedLayer");
        if (!dstRT || !dstRT->GetColorAttachment(0))
            return 0;

        m_SavedLayerRTs.push_back(dstRT);

        const float fbW = static_cast<float>(m_FramebufferWidth);
        const float fbH = static_cast<float>(m_FramebufferHeight);
        const glm::vec2 uvMin(static_cast<float>(x0) / fbW, static_cast<float>(y0) / fbH);
        const glm::vec2 uvMax(static_cast<float>(x1) / fbW, static_cast<float>(y1) / fbH);

        RmlDrawUniform u;
        u.transform = glm::ortho(0.0f, static_cast<float>(copyW), static_cast<float>(copyH), 0.0f);
        u.clipOrColor0.x = 1.0f;

        uint32_t idxOff = 0;
        const uint32_t idxCnt = AppendFullscreenQuadGeometry({ 0.0f, 0.0f }, { static_cast<float>(copyW), static_cast<float>(copyH) }, uvMin, uvMax, idxOff);
        const uint32_t uIdx = AppendUniform(u);

        RmlCommand copyCmd;
        copyCmd.type = RmlCommandType::CopyLayerToTarget;
        copyCmd.copySrcLayer = srcSlot;
        copyCmd.copyDstRT = dstRT;
        copyCmd.indexOffset = idxOff;
        copyCmd.indexCount = idxCnt;
        copyCmd.drawUniformIndex = uIdx;
        m_FrameCommands.push_back(std::move(copyCmd));

        const Rml::TextureHandle handle = static_cast<Rml::TextureHandle>(m_NextTextureHandle++);
        m_Textures.emplace(handle, dstRT->GetColorAttachment(0));
        return handle;
    }

    Rml::CompiledFilterHandle RmlUiRenderInterface::SaveLayerAsMaskImage()
    {
        const Rml::TextureHandle texHandle = SaveLayerAsTexture();
        auto *filter = new CompiledFilter();
        filter->type = FilterType::MaskImage;
        if (auto it = m_Textures.find(texHandle); it != m_Textures.end() && it->second)
        {
            filter->maskTexIndex = it->second->GetBindlessIndex();
        }
        return reinterpret_cast<Rml::CompiledFilterHandle>(filter);
    }

    Rml::CompiledFilterHandle RmlUiRenderInterface::CompileFilter(const Rml::String &name, const Rml::Dictionary &parameters)
    {
        CompiledFilter filter;

        if (name == "opacity")
        {
            filter.type = FilterType::Passthrough;
            filter.blendFactor = Rml::Get(parameters, "value", 1.0f);
        }
        else if (name == "blur")
        {
            filter.type = FilterType::Blur;
            filter.sigma = Rml::Get(parameters, "sigma", 1.0f);
        }
        else if (name == "drop-shadow")
        {
            filter.type = FilterType::DropShadow;
            filter.sigma = Rml::Get(parameters, "sigma", 0.0f);
            filter.color = ColorToPremultipliedVec4(Rml::Get(parameters, "color", Rml::Colourb()));
            const Rml::Vector2f off = Rml::Get(parameters, "offset", Rml::Vector2f(0.0f));
            filter.offset = glm::vec2(off.x, off.y);
        }
        else if (name == "brightness")
        {
            filter.type = FilterType::ColorMatrix;
            const float value = Rml::Get(parameters, "value", 1.0f);
            filter.colorMatrix = glm::mat4(
                value, 0.0f, 0.0f, 0.0f,
                0.0f, value, 0.0f, 0.0f,
                0.0f, 0.0f, value, 0.0f,
                0.0f, 0.0f, 0.0f, 1.0f);
        }
        else if (name == "contrast")
        {
            filter.type = FilterType::ColorMatrix;
            const float value = Rml::Get(parameters, "value", 1.0f);
            const float grayness = 0.5f - 0.5f * value;
            filter.colorMatrix = glm::mat4(
                value, 0.0f, 0.0f, 0.0f,
                0.0f, value, 0.0f, 0.0f,
                0.0f, 0.0f, value, 0.0f,
                grayness, grayness, grayness, 1.0f);
        }
        else if (name == "invert")
        {
            filter.type = FilterType::ColorMatrix;
            const float value = std::clamp(Rml::Get(parameters, "value", 1.0f), 0.0f, 1.0f);
            const float inv = 1.0f - 2.0f * value;
            filter.colorMatrix = glm::mat4(
                inv, 0.0f, 0.0f, 0.0f,
                0.0f, inv, 0.0f, 0.0f,
                0.0f, 0.0f, inv, 0.0f,
                value, value, value, 1.0f);
        }
        else if (name == "grayscale")
        {
            filter.type = FilterType::ColorMatrix;
            const float value = Rml::Get(parameters, "value", 1.0f);
            const float rev = 1.0f - value;
            const glm::vec3 g = value * glm::vec3(0.2126f, 0.7152f, 0.0722f);
            filter.colorMatrix = glm::mat4(
                g.x + rev, g.x,       g.x,       0.0f,
                g.y,       g.y + rev, g.y,       0.0f,
                g.z,       g.z,       g.z + rev, 0.0f,
                0.0f,      0.0f,      0.0f,      1.0f);
        }
        else if (name == "sepia")
        {
            filter.type = FilterType::ColorMatrix;
            const float value = Rml::Get(parameters, "value", 1.0f);
            const float rev = 1.0f - value;
            const glm::vec3 rMix = value * glm::vec3(0.393f, 0.769f, 0.189f);
            const glm::vec3 gMix = value * glm::vec3(0.349f, 0.686f, 0.168f);
            const glm::vec3 bMix = value * glm::vec3(0.272f, 0.534f, 0.131f);
            filter.colorMatrix = glm::mat4(
                rMix.x + rev, gMix.x,       bMix.x,       0.0f,
                rMix.y,       gMix.y + rev, bMix.y,       0.0f,
                rMix.z,       gMix.z,       bMix.z + rev, 0.0f,
                0.0f,         0.0f,         0.0f,         1.0f);
        }
        else if (name == "hue-rotate")
        {
            filter.type = FilterType::ColorMatrix;
            const float value = Rml::Get(parameters, "value", 1.0f);
            const float s = std::sin(value);
            const float c = std::cos(value);
            filter.colorMatrix = glm::mat4(
                0.213f + 0.787f * c - 0.213f * s, 0.213f - 0.213f * c + 0.143f * s, 0.213f - 0.213f * c - 0.787f * s, 0.0f,
                0.715f - 0.715f * c - 0.715f * s, 0.715f + 0.285f * c + 0.140f * s, 0.715f - 0.715f * c + 0.715f * s, 0.0f,
                0.072f - 0.072f * c + 0.928f * s, 0.072f - 0.072f * c - 0.283f * s, 0.072f + 0.928f * c + 0.072f * s, 0.0f,
                0.0f, 0.0f, 0.0f, 1.0f);
        }
        else if (name == "saturate")
        {
            filter.type = FilterType::ColorMatrix;
            const float value = Rml::Get(parameters, "value", 1.0f);
            filter.colorMatrix = glm::mat4(
                0.213f + 0.787f * value, 0.213f - 0.213f * value, 0.213f - 0.213f * value, 0.0f,
                0.715f - 0.715f * value, 0.715f + 0.285f * value, 0.715f - 0.715f * value, 0.0f,
                0.072f - 0.072f * value, 0.072f - 0.072f * value, 0.072f + 0.928f * value, 0.0f,
                0.0f, 0.0f, 0.0f, 1.0f);
        }

        if (filter.type != FilterType::Invalid)
        {
            return reinterpret_cast<Rml::CompiledFilterHandle>(new CompiledFilter(filter));
        }

        LOG_WARN("[RmlUi] Unsupported filter type '{}'", name);
        return 0;
    }

    void RmlUiRenderInterface::ReleaseFilter(Rml::CompiledFilterHandle filter)
    {
        delete reinterpret_cast<CompiledFilter *>(filter);
    }

    Rml::CompiledShaderHandle RmlUiRenderInterface::CompileShader(const Rml::String &name, const Rml::Dictionary &parameters)
    {
        auto applyColorStopList = [](CompiledShaderData &shader, const Rml::Dictionary &shaderParams)
        {
            auto it = shaderParams.find("color_stop_list");
            if (it == shaderParams.end() || it->second.GetType() != Rml::Variant::COLORSTOPLIST)
                return;

            const Rml::ColorStopList &stops = it->second.GetReference<Rml::ColorStopList>();
            const int numStops = std::min(static_cast<int>(stops.size()), kMaxGradientStops);
            shader.stopPositions.resize(numStops);
            shader.stopColors.resize(numStops);
            for (int i = 0; i < numStops; ++i)
            {
                shader.stopPositions[i] = stops[i].position.number;
                shader.stopColors[i] = ColourPremultipliedToVec4(stops[i].color);
            }
        };

        CompiledShaderData shader;
        if (name == "linear-gradient")
        {
            shader.type = CompiledShaderType::Gradient;
            const bool repeating = Rml::Get(parameters, "repeating", false);
            shader.gradientFunction = repeating ? 3 : 0;
            const Rml::Vector2f p0 = Rml::Get(parameters, "p0", Rml::Vector2f(0.0f));
            const Rml::Vector2f p1 = Rml::Get(parameters, "p1", Rml::Vector2f(0.0f));
            shader.p = glm::vec2(p0.x, p0.y);
            shader.v = glm::vec2(p1.x - p0.x, p1.y - p0.y);
            applyColorStopList(shader, parameters);
        }
        else if (name == "radial-gradient")
        {
            shader.type = CompiledShaderType::Gradient;
            const bool repeating = Rml::Get(parameters, "repeating", false);
            shader.gradientFunction = repeating ? 4 : 1;
            const Rml::Vector2f center = Rml::Get(parameters, "center", Rml::Vector2f(0.0f));
            const Rml::Vector2f radius = Rml::Get(parameters, "radius", Rml::Vector2f(1.0f));
            shader.p = glm::vec2(center.x, center.y);
            shader.v = glm::vec2(
                radius.x != 0.0f ? (1.0f / radius.x) : 1.0f,
                radius.y != 0.0f ? (1.0f / radius.y) : 1.0f);
            applyColorStopList(shader, parameters);
        }
        else if (name == "conic-gradient")
        {
            shader.type = CompiledShaderType::Gradient;
            const bool repeating = Rml::Get(parameters, "repeating", false);
            shader.gradientFunction = repeating ? 5 : 2;
            const Rml::Vector2f center = Rml::Get(parameters, "center", Rml::Vector2f(0.0f));
            const float angle = Rml::Get(parameters, "angle", 0.0f);
            shader.p = glm::vec2(center.x, center.y);
            shader.v = glm::vec2(std::cos(angle), std::sin(angle));
            applyColorStopList(shader, parameters);
        }
        else if (name == "shader")
        {
            const Rml::String value = Rml::Get(parameters, "value", Rml::String());
            if (value == "creation")
            {
                shader.type = CompiledShaderType::Creation;
                const Rml::Vector2f dims = Rml::Get(parameters, "dimensions", Rml::Vector2f(1.0f));
                shader.dimensions = glm::vec2(dims.x, dims.y);
            }
        }

        if (shader.type != CompiledShaderType::Invalid)
        {
            return reinterpret_cast<Rml::CompiledShaderHandle>(new CompiledShaderData(std::move(shader)));
        }

        LOG_WARN("[RmlUi] Unsupported shader type '{}'", name);
        return 0;
    }

    void RmlUiRenderInterface::RenderShader(
        Rml::CompiledShaderHandle shader_handle,
        Rml::CompiledGeometryHandle geometry_handle,
        Rml::Vector2f translation,
        Rml::TextureHandle texture)
    {
        (void)texture;
        if (!shader_handle || !geometry_handle)
            return;

        auto geomIt = m_Geometries.find(geometry_handle);
        if (geomIt == m_Geometries.end())
            return;

        const CompiledGeometryData &geom = geomIt->second;
        if (geom.vertices.empty() || geom.indices.empty())
            return;

        const CompiledShaderData &shader = *reinterpret_cast<const CompiledShaderData *>(shader_handle);
        RmlDrawUniform uniform;
        uniform.transform = m_HasTransform ? (m_Projection * m_View * m_Transform) : (m_Projection * m_View);

        RmlShaderProgram program = RmlShaderProgram::Color;
        if (shader.type == CompiledShaderType::Gradient)
        {
            program = RmlShaderProgram::Gradient;
            uniform.translateAndParams = glm::vec4(translation.x, translation.y, 0.0f, 0.0f);
            const int numStops = std::min(static_cast<int>(shader.stopColors.size()), kMaxGradientStops);
            uniform.gradInfo = glm::ivec4(shader.gradientFunction, numStops, 0, 0);
            uniform.gradPoints = glm::vec4(shader.p.x, shader.p.y, shader.v.x, shader.v.y);
            for (int i = 0; i < numStops; ++i)
            {
                uniform.stopColors[i] = shader.stopColors[i];
                uniform.stopPositions[i >> 2][i & 3] = shader.stopPositions[i];
            }
        }
        else if (shader.type == CompiledShaderType::Creation)
        {
            program = RmlShaderProgram::Creation;
            uniform.translateAndParams = glm::vec4(translation.x, translation.y, shader.dimensions.x, shader.dimensions.y);
            uniform.clipOrColor0.y = static_cast<float>(Rml::GetSystemInterface() ? Rml::GetSystemInterface()->GetElapsedTime() : 0.0);
        }

        uint32_t indexOffset = 0;
        const uint32_t indexCount = AppendGeometry(geom, uniform, indexOffset);
        const uint32_t uniformIdx = AppendUniform(uniform);
        const uint32_t targetLayer = m_LayerStack.empty() ? 0u : m_LayerStack.back();

        RecordDraw(
            program,
            RmlPipelineBlend::PremultipliedAlpha,
            m_ClipMaskEnabled ? RmlStencilMode::TestEqual : RmlStencilMode::Off,
            m_StencilTestRef,
            targetLayer,
            indexOffset,
            indexCount,
            uniformIdx,
            0,
            0,
            m_ScissorEnabled,
            m_ScissorRect);
    }

    void RmlUiRenderInterface::ReleaseShader(Rml::CompiledShaderHandle shader)
    {
        delete reinterpret_cast<CompiledShaderData *>(shader);
    }

    // -------------------------------------------------------------------------
    // RmlUiSystemInterface
    // -------------------------------------------------------------------------
    RmlUiSystemInterface::RmlUiSystemInterface()
        : m_StartCounter(SDL_GetPerformanceCounter())
    {
        RefreshWindowHandle();
    }

    RmlUiSystemInterface::~RmlUiSystemInterface()
    {
        if (Rml::GetSystemInterface() == this)
            Rml::SetSystemInterface(nullptr);
    }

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
        if (type == Rml::Log::LT_ERROR || type == Rml::Log::LT_ASSERT || type == Rml::Log::LT_WARNING || type == Rml::Log::LT_INFO || type == Rml::Log::LT_ALWAYS)
        {
            RmlUiDiagnostic diag;
            switch (type)
            {
            case Rml::Log::LT_ERROR:
            case Rml::Log::LT_ASSERT:
                diag.level = "error";
                break;
            case Rml::Log::LT_WARNING:
                diag.level = "warning";
                break;
            default:
                diag.level = "info";
                break;
            }
            diag.message = message;
            ParseDiagnosticLocation(message, diag.file, diag.line);

            std::lock_guard<std::mutex> lock(s_DiagnosticsMutex);
            diag.id = s_NextDiagnosticId++;
            s_DiagnosticsRing.push_back(std::move(diag));
            while (s_DiagnosticsRing.size() > kMaxDiagnosticsCount)
                s_DiagnosticsRing.pop_front();
        }

        // Guard against RmlUi logging during late shutdown after Logger::Shutdown().
        if (!Logger::GetLogger())
            return true;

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

    std::vector<RmlUiDiagnostic> RmlUiSystemInterface::GetDiagnostics(uint64_t sinceId)
    {
        std::lock_guard<std::mutex> lock(s_DiagnosticsMutex);
        std::vector<RmlUiDiagnostic> out;
        for (const auto &d : s_DiagnosticsRing)
        {
            if (d.id > sinceId)
                out.push_back(d);
        }
        return out;
    }

    uint64_t RmlUiSystemInterface::GetLatestDiagnosticId()
    {
        std::lock_guard<std::mutex> lock(s_DiagnosticsMutex);
        return s_NextDiagnosticId > 0 ? (s_NextDiagnosticId - 1) : 0;
    }

    void RmlUiSystemInterface::ClearDiagnostics()
    {
        std::lock_guard<std::mutex> lock(s_DiagnosticsMutex);
        s_DiagnosticsRing.clear();
    }

    // -------------------------------------------------------------------------
    // RmlUiFileInterface
    // -------------------------------------------------------------------------
    RmlUiFileInterface::~RmlUiFileInterface()
    {
        if (Rml::GetFileInterface() == this)
            Rml::SetFileInterface(nullptr);
    }

    std::string RmlUiFileInterface::SanitizeDocumentUrl(const std::string &path)
    {
        if (path.empty())
            return "inline.rml";

        std::string norm = path;
        std::replace(norm.begin(), norm.end(), '\\', '/');

        if (norm.rfind("file://", 0) == 0)
            return norm;

        std::error_code ec;
        const std::filesystem::path rawPath(norm);
        if (rawPath.is_absolute())
        {
            if (Ref<Project> project = Project::GetActive())
            {
                const std::filesystem::path assetDir = project->GetAssetDirectory();
                if (!assetDir.empty())
                {
                    const std::filesystem::path rel = std::filesystem::relative(rawPath, assetDir, ec);
                    if (!ec && !rel.empty())
                    {
                        const std::string relStr = rel.generic_string();
                        if (relStr.rfind("..", 0) != 0)
                            return relStr;
                    }
                    ec.clear();
                }

                const std::filesystem::path projDir = project->GetDirectory();
                if (!projDir.empty())
                {
                    const std::filesystem::path rel = std::filesystem::relative(rawPath, projDir, ec);
                    if (!ec && !rel.empty())
                    {
                        const std::string relStr = rel.generic_string();
                        if (relStr.rfind("..", 0) != 0)
                            return relStr;
                    }
                    ec.clear();
                }
            }

            if (norm.size() >= 2 && std::isalpha(static_cast<unsigned char>(norm[0])) && norm[1] == ':')
            {
                return "file:///" + norm;
            }
        }

        return norm;
    }

    std::filesystem::path RmlUiFileInterface::ResolvePath(const std::string &path)
    {
        if (path.empty())
            return {};

        std::string stripped = path;
        if (stripped.rfind("file:///", 0) == 0)
        {
            stripped = stripped.substr(8);
        }
        else if (stripped.rfind("file://", 0) == 0)
        {
            stripped = stripped.substr(7);
        }

        std::filesystem::path p = std::filesystem::path(stripped).lexically_normal();
        std::error_code ec;
        if (p.is_absolute() && std::filesystem::exists(p, ec))
        {
            return std::filesystem::weakly_canonical(p, ec);
        }

        if (Ref<Project> project = Project::GetActive())
        {
            std::filesystem::path candidate = (project->GetAssetDirectory() / p).lexically_normal();
            if (std::filesystem::exists(candidate, ec))
            {
                return std::filesystem::weakly_canonical(candidate, ec);
            }

            candidate = project->GetProjectFilepath(p).lexically_normal();
            if (std::filesystem::exists(candidate, ec))
            {
                return std::filesystem::weakly_canonical(candidate, ec);
            }
        }

        std::filesystem::path resourcesCandidate = (std::filesystem::path("resources") / p).lexically_normal();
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
            return 0;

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
            return 0;
        const long pos = std::ftell(fp);
        return pos >= 0 ? static_cast<size_t>(pos) : 0;
    }

    size_t RmlUiFileInterface::Length(Rml::FileHandle file)
    {
        FILE *fp = reinterpret_cast<FILE *>(file);
        if (!fp)
            return 0;
        const long current = std::ftell(fp);
        std::fseek(fp, 0, SEEK_END);
        const long endPos = std::ftell(fp);
        std::fseek(fp, current >= 0 ? current : 0, SEEK_SET);
        return endPos >= 0 ? static_cast<size_t>(endPos) : 0;
    }
}
