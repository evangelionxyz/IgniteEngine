// Copyright (c) 2026 Evangelion Manuhutu
// Virtualized Geometry (Nanite-like, no Mesh Shaders) render passes:
//   - Per-camera visibility / SW 64-bit / overdraw target allocation
//   - Candidate collection & lazy pool upload
//   - Two-pass Hi-Z compute culling + HW Indirect vertex-pulling + Compute SW raster + SV_Depth merge
//   - Fullscreen octahedral normal prepass (for GTAO / SSR / SCGI)
//   - Deferred Visibility Buffer OpenPBR resolve (analytical derivatives)
//   - Compute debug visualizer (render modes 18..23)

#include "ignite_pch.hpp"
#include "ignite/graphics/texture_streamer.hpp"
#include "ignite/graphics/shader.hpp"
#include "scene_renderer_internal.hpp"

#include <cstring>

namespace ignite
{
    namespace
    {
        struct VGeomHWPush
        {
            uint32_t useRemap = 0u;
            uint32_t trackOverdraw = 0u;
        };

        struct VGeomSWClearCB
        {
            glm::uvec2 screenSize{ 1u, 1u };
            uint32_t clearSW = 0u;
            uint32_t clearOverdraw = 0u;
        };

        struct VGeomSWCB
        {
            glm::uvec2 screenSize{ 1u, 1u };
            uint32_t useRemap = 0u;
            uint32_t trackOverdraw = 0u;
        };

        struct VGeomScreenSizeCB
        {
            glm::uvec2 screenSize{ 1u, 1u };
            glm::uvec2 _pad{ 0u, 0u };
        };

        struct VGeomDebugCB
        {
            glm::uvec2 outputSize{ 1u, 1u };
            int32_t renderMode = RENDER_MODE_VGEOM_CLUSTERS;
            uint32_t maxLodLevel = 8u;
            float overdrawScale = 16.0f;
            uint32_t hasOverdrawTex = 0u;
            glm::uvec2 _pad{ 0u, 0u };
        };

        void TransitionTextureIfNeeded(
            nri::CommandBuffer *cmd,
            const Ref<Texture> &tex,
            nri::Layout layout,
            nri::AccessBits access,
            nri::StageBits stages,
            bool isDepth = false)
        {
            if (!cmd || !tex || !tex->GetHandle())
                return;
            if (tex->GetCurrentLayout() == layout
                && (tex->GetCurrentAccess() | access) == tex->GetCurrentAccess()
                && (tex->GetCurrentStages() | stages) == tex->GetCurrentStages())
            {
                return;
            }
            nri::TextureBarrierDesc b = {};
            b.texture = tex->GetHandle();
            if (tex->GetCurrentLayout() != nri::Layout::UNDEFINED)
            {
                b.before = { tex->GetCurrentAccess(), tex->GetCurrentLayout(), tex->GetCurrentStages() };
            }
            else
            {
                b.before = { nri::AccessBits::NONE, nri::Layout::UNDEFINED, nri::StageBits::NONE };
            }
            b.after = { access, layout, stages };
            b.mipOffset = 0;
            b.mipNum = nri::REMAINING;
            b.layerOffset = 0;
            b.layerNum = nri::REMAINING;
            if (isDepth)
            {
                const nri::Format fmt = tex->GetFormat();
                const bool hasStencil = (fmt == nri::Format::D24_UNORM_S8_UINT || fmt == nri::Format::D32_SFLOAT_S8_UINT);
                b.planes = hasStencil ? (nri::PlaneBits::DEPTH | nri::PlaneBits::STENCIL) : nri::PlaneBits::DEPTH;
            }
            else
            {
                b.planes = nri::PlaneBits::ALL;
            }
            nri::BarrierDesc bd = {};
            bd.textures = &b;
            bd.textureNum = 1;
            DeviceManager::GetInstance()->GetCoreInterface().CmdBarrier(*cmd, bd);
            tex->SetCurrentState(layout, access, stages);
        }

        void TransitionBufferBarrier(
            nri::CommandBuffer *cmd,
            nri::Buffer *buf,
            nri::AccessBits beforeAccess, nri::StageBits beforeStages,
            nri::AccessBits afterAccess, nri::StageBits afterStages)
        {
            if (!cmd || !buf)
                return;
            nri::BufferBarrierDesc b = {};
            b.buffer = buf;
            b.before = { beforeAccess, beforeStages };
            b.after = { afterAccess, afterStages };
            nri::BarrierDesc bd = {};
            bd.buffers = &b;
            bd.bufferNum = 1;
            DeviceManager::GetInstance()->GetCoreInterface().CmdBarrier(*cmd, bd);
        }

        void InsertAttachmentToAttachmentBarrier(
            nri::CommandBuffer *cmd,
            RenderTarget *fb,
            bool includeColor,
            bool includeDepth)
        {
            if (!cmd || !fb)
                return;

            std::array<nri::TextureBarrierDesc, 9> barriers{};
            uint32_t count = 0;

            if (includeColor)
            {
                const uint32_t colorCount = fb->GetColorAttachmentCount();
                for (uint32_t i = 0; i < colorCount && count < barriers.size(); ++i)
                {
                    Ref<Texture> colorTex = fb->GetColorAttachment(i);
                    if (!colorTex || !colorTex->GetHandle())
                        continue;

                    nri::TextureBarrierDesc b = {};
                    b.texture = colorTex->GetHandle();
                    b.before = { nri::AccessBits::COLOR_ATTACHMENT, nri::Layout::COLOR_ATTACHMENT, nri::StageBits::COLOR_ATTACHMENT };
                    b.after = { nri::AccessBits::COLOR_ATTACHMENT, nri::Layout::COLOR_ATTACHMENT, nri::StageBits::COLOR_ATTACHMENT };
                    b.mipOffset = 0;
                    b.mipNum = nri::REMAINING;
                    b.layerOffset = 0;
                    b.layerNum = nri::REMAINING;
                    b.planes = nri::PlaneBits::ALL;
                    barriers[count++] = b;
                    colorTex->SetCurrentState(nri::Layout::COLOR_ATTACHMENT, nri::AccessBits::COLOR_ATTACHMENT, nri::StageBits::COLOR_ATTACHMENT);
                }
            }

            if (includeDepth && count < barriers.size())
            {
                if (Ref<Texture> depthTex = fb->GetDepthAttachment(); depthTex && depthTex->GetHandle())
                {
                    const nri::Format fmt = depthTex->GetFormat();
                    const bool hasStencil = (fmt == nri::Format::D24_UNORM_S8_UINT || fmt == nri::Format::D32_SFLOAT_S8_UINT);

                    nri::TextureBarrierDesc b = {};
                    b.texture = depthTex->GetHandle();
                    b.before = { nri::AccessBits::DEPTH_STENCIL_ATTACHMENT_WRITE, nri::Layout::DEPTH_STENCIL_ATTACHMENT, nri::StageBits::DEPTH_STENCIL_ATTACHMENT };
                    b.after = { nri::AccessBits::DEPTH_STENCIL_ATTACHMENT_READ | nri::AccessBits::DEPTH_STENCIL_ATTACHMENT_WRITE, nri::Layout::DEPTH_STENCIL_ATTACHMENT, nri::StageBits::DEPTH_STENCIL_ATTACHMENT };
                    b.mipOffset = 0;
                    b.mipNum = nri::REMAINING;
                    b.layerOffset = 0;
                    b.layerNum = nri::REMAINING;
                    b.planes = hasStencil ? (nri::PlaneBits::DEPTH | nri::PlaneBits::STENCIL) : nri::PlaneBits::DEPTH;
                    barriers[count++] = b;
                    depthTex->SetCurrentState(nri::Layout::DEPTH_STENCIL_ATTACHMENT,
                        nri::AccessBits::DEPTH_STENCIL_ATTACHMENT_READ | nri::AccessBits::DEPTH_STENCIL_ATTACHMENT_WRITE,
                        nri::StageBits::DEPTH_STENCIL_ATTACHMENT);
                }
            }

            if (count > 0)
            {
                nri::BarrierDesc bd = {};
                bd.textures = barriers.data();
                bd.textureNum = count;
                DeviceManager::GetInstance()->GetCoreInterface().CmdBarrier(*cmd, bd);
            }
        }

        // Creates a graphics pipeline explicitly with ZERO vertex input attributes (vertex-pulling / SV_VertexID).
        Ref<GraphicsPipeline> CreateNoVertexInputPipeline(
            const char *name,
            const std::vector<Ref<Shader>> &shaders,
            const std::vector<BindingLayoutDesc> &layouts,
            RenderTarget *fb,
            const GraphicsPipelineParams &params)
        {
            auto *dm = DeviceManager::GetInstance();
            nri::Device *device = dm ? dm->GetDevice() : nullptr;
            if (!device || !fb)
                return nullptr;

            Ref<GraphicsPipeline> gp = GraphicsPipeline::Create(name);
            gp->SetShaders(shaders);
            for (const auto &l : layouts)
                gp->AddBindingLayout(l);
            gp->Build(fb, params);
            return gp;
        }
    }

    Ref<BindingSet> SceneRenderer::GetOrCreateVGeomBindingSet(
        const BindingSetDesc &desc,
        nri::PipelineLayout *layout,
        uint32_t setIndex,
        const char *name)
    {
        if (!layout)
            return nullptr;

        const uint64_t poolGen = m_VirtualGeometryPool ? m_VirtualGeometryPool->GetPoolGeneration() : 0u;
        if (poolGen != m_VGeomCachedPoolGen)
        {
            m_VGeomBindingSetCache.clear();
            m_VGeomCachedPoolGen = poolGen;
        }

        // FNV-1a 64-bit hash over layout, setIndex, and every BindingSetItem.
        uint64_t hash = 14695981039346656037ull;
        auto mix = [&](uint64_t v)
        {
            hash ^= v;
            hash *= 1099511628211ull;
        };
        mix(reinterpret_cast<uintptr_t>(layout));
        mix(setIndex);
        for (const auto &item : desc.bindings)
        {
            mix(item.rangeIndex);
            mix(item.baseDescriptor);
            mix(reinterpret_cast<uintptr_t>(item.descriptor));
            mix(item.isPushConstants ? 1ull : 0ull);
        }

        auto &bucket = m_VGeomBindingSetCache[hash];
        for (const auto &entry : bucket)
        {
            if (entry.layout == layout && entry.setIndex == setIndex && entry.desc == desc)
            {
                if (entry.set && entry.set->GetHandle())
                    return entry.set;
            }
        }

        Ref<BindingSet> bs = BindingSet::Create(name, layout, setIndex, desc);
        if (bs && bs->GetHandle())
        {
            bucket.push_back({ layout, setIndex, desc, bs });
        }
        return bs;
    }

    void SceneRenderer::DestroyVGeomTargetBuffers(CameraRenderTarget *target)
    {
        m_VGeomBindingSetCache.clear();
        if (!target)
            return;
        auto *dm = DeviceManager::GetInstance();
        if (dm && dm->GetDevice())
        {
            const auto &nri = dm->GetCoreInterface();
            if (target->vgeomSWVisSRV) { nri.DestroyDescriptor(target->vgeomSWVisSRV); target->vgeomSWVisSRV = nullptr; }
            if (target->vgeomSWVisUAV) { nri.DestroyDescriptor(target->vgeomSWVisUAV); target->vgeomSWVisUAV = nullptr; }
            if (target->vgeomSWVisBuffer) { nri.DestroyBuffer(target->vgeomSWVisBuffer); target->vgeomSWVisBuffer = nullptr; }
        }
        target->vgeomSWVisSRV = nullptr;
        target->vgeomSWVisUAV = nullptr;
        target->vgeomSWVisBuffer = nullptr;
        target->vgeomSWVisWidth = 0;
        target->vgeomSWVisHeight = 0;
    }

    void SceneRenderer::EnsureVGeomTargets(
        Ref<CameraRenderTarget> target,
        uint32_t renderWidth,
        uint32_t renderHeight,
        bool needsOverdraw,
        bool needsSW,
        bool useSeparateDepth)
    {
        if (!target)
            return;

        const uint32_t safeW = std::max(1u, renderWidth);
        const uint32_t safeH = std::max(1u, renderHeight);

        Ref<Texture> sharedDepth = nullptr;
        if (!useSeparateDepth)
        {
            if (target->sceneRT && target->msaaSampleCount == 1)
                sharedDepth = target->sceneRT->GetDepthAttachment();
            else if (target->depthPrepassRT && target->depthPrepassRT->GetDepthAttachment())
                sharedDepth = target->depthPrepassRT->GetDepthAttachment();
        }

        const bool visTexNeedsCreate = !target->vgeomVisTex
            || target->vgeomVisTex->GetWidth() != static_cast<int>(safeW)
            || target->vgeomVisTex->GetHeight() != static_cast<int>(safeH);
        const bool visRTNeedsCreate = visTexNeedsCreate
            || !target->vgeomVisRT
            || target->vgeomVisRT->GetWidth() != safeW
            || target->vgeomVisRT->GetHeight() != safeH
            || target->vgeomVisRT->GetCreateInfo().depthAttachmentOverride != sharedDepth;

        if (visRTNeedsCreate)
        {
            if (!m_ResizeWaitedThisFrame)
            {
                GPUUploadSync::DeviceWaitIdle(m_Device);
                m_ResizeWaitedThisFrame = true;
            }
            target->vgeomVisRT.reset();
            target->vgeomVisTex.reset();

            TextureCreateInfo visCI{};
            visCI.width = safeW;
            visCI.height = safeH;
            visCI.format = nri::Format::R32_UINT;
            visCI.isRenderTarget = true;
            visCI.isUAV = true;
            visCI.bindless = false;
            visCI.samplerLinearFiltering = false;
            visCI.initialLayout = nri::Layout::SHADER_RESOURCE;
            visCI.initialAccess = nri::AccessBits::SHADER_RESOURCE;
            visCI.initialStages = nri::StageBits::FRAGMENT_SHADER | nri::StageBits::COMPUTE_SHADER;
            visCI.keepInitialState = true;
            target->vgeomVisTex = Texture::Create(visCI, "[VGeom] Visibility Buffer");

            RenderTargetCreateInfo rtCI{};
            rtCI.width = safeW;
            rtCI.height = safeH;
            rtCI.sampleCount = 1;
            rtCI.colorAttachmentOverrides = { target->vgeomVisTex };
            rtCI.depthAttachmentOverride = sharedDepth;
            rtCI.attachments = {
                FramebufferAttachments{ "[VGeom Vis Color]", nri::Format::R32_UINT, nri::Layout::COLOR_ATTACHMENT },
                FramebufferAttachments{ "[VGeom Depth]", nri::Format::D32_SFLOAT_S8_UINT, nri::Layout::DEPTH_STENCIL_ATTACHMENT }
            };
            target->vgeomVisRT = RenderTarget::Create(rtCI, "[VGeom] Visibility RT");
            target->vgeomPrevHiZValid = false;
        }

        if (needsOverdraw)
        {
            const bool odNeedsCreate = !target->vgeomOverdrawTex
                || target->vgeomOverdrawTex->GetWidth() != static_cast<int>(safeW)
                || target->vgeomOverdrawTex->GetHeight() != static_cast<int>(safeH);
            if (odNeedsCreate)
            {
                if (!m_ResizeWaitedThisFrame)
                {
                    GPUUploadSync::DeviceWaitIdle(m_Device);
                    m_ResizeWaitedThisFrame = true;
                }
                TextureCreateInfo odCI{};
                odCI.width = safeW;
                odCI.height = safeH;
                odCI.format = nri::Format::R32_UINT;
                odCI.isRenderTarget = false;
                odCI.isUAV = true;
                odCI.bindless = false;
                odCI.samplerLinearFiltering = false;
                odCI.initialLayout = nri::Layout::SHADER_RESOURCE_STORAGE;
                odCI.initialAccess = nri::AccessBits::SHADER_RESOURCE_STORAGE;
                odCI.initialStages = nri::StageBits::FRAGMENT_SHADER | nri::StageBits::COMPUTE_SHADER;
                odCI.keepInitialState = true;
                target->vgeomOverdrawTex = Texture::Create(odCI, "[VGeom] Overdraw Tex");
            }
        }
        else if (target->vgeomOverdrawTex)
        {
            if (!m_ResizeWaitedThisFrame)
            {
                GPUUploadSync::DeviceWaitIdle(m_Device);
                m_ResizeWaitedThisFrame = true;
            }
            target->vgeomOverdrawTex.reset();
        }

        if (!m_VGeomDummyOverdrawTex)
        {
            TextureCreateInfo dummyCI{};
            dummyCI.width = 1;
            dummyCI.height = 1;
            dummyCI.format = nri::Format::R32_UINT;
            dummyCI.isRenderTarget = false;
            dummyCI.isUAV = true;
            dummyCI.bindless = false;
            dummyCI.samplerLinearFiltering = false;
            dummyCI.initialLayout = nri::Layout::SHADER_RESOURCE_STORAGE;
            dummyCI.initialAccess = nri::AccessBits::SHADER_RESOURCE_STORAGE;
            dummyCI.initialStages = nri::StageBits::FRAGMENT_SHADER | nri::StageBits::COMPUTE_SHADER;
            dummyCI.keepInitialState = true;
            m_VGeomDummyOverdrawTex = Texture::Create(dummyCI, "[VGeom] Dummy Overdraw 1x1");
        }

        if (needsSW)
        {
            const bool swNeedsCreate = !target->vgeomSWVisBuffer
                || target->vgeomSWVisWidth != safeW
                || target->vgeomSWVisHeight != safeH;
            if (swNeedsCreate)
            {
                if (!m_ResizeWaitedThisFrame)
                {
                    GPUUploadSync::DeviceWaitIdle(m_Device);
                    m_ResizeWaitedThisFrame = true;
                }
                DestroyVGeomTargetBuffers(target.get());

                auto *dm = DeviceManager::GetInstance();
                const auto &nri = dm->GetCoreInterface();
                const uint64_t pixelCount = static_cast<uint64_t>(safeW) * static_cast<uint64_t>(safeH);
                const uint64_t byteSize = pixelCount * sizeof(uint64_t);

                nri::BufferDesc bd = {};
                bd.size = byteSize;
                bd.usage = nri::BufferUsageBits::SHADER_RESOURCE | nri::BufferUsageBits::SHADER_RESOURCE_STORAGE;
                bd.structureStride = sizeof(uint64_t);
                if (nri.CreateCommittedBuffer(*dm->GetDevice(), nri::MemoryLocation::DEVICE, 1.0f, bd, target->vgeomSWVisBuffer) == nri::Result::SUCCESS && target->vgeomSWVisBuffer)
                {
                    nri.SetDebugName(target->vgeomSWVisBuffer, "[VGeom] SW 64-bit VisBuffer");

                    nri::BufferViewDesc uavDesc = {};
                    uavDesc.buffer = target->vgeomSWVisBuffer;
                    uavDesc.type = nri::BufferView::STORAGE_STRUCTURED_BUFFER;
                    uavDesc.size = byteSize;
                    uavDesc.structureStride = sizeof(uint64_t);
                    nri.CreateBufferView(uavDesc, target->vgeomSWVisUAV);

                    nri::BufferViewDesc srvDesc = {};
                    srvDesc.buffer = target->vgeomSWVisBuffer;
                    srvDesc.type = nri::BufferView::STRUCTURED_BUFFER;
                    srvDesc.size = byteSize;
                    srvDesc.structureStride = sizeof(uint64_t);
                    nri.CreateBufferView(srvDesc, target->vgeomSWVisSRV);

                    target->vgeomSWVisWidth = safeW;
                    target->vgeomSWVisHeight = safeH;
                }
            }
        }
        else if (target->vgeomSWVisBuffer)
        {
            if (!m_ResizeWaitedThisFrame)
            {
                GPUUploadSync::DeviceWaitIdle(m_Device);
                m_ResizeWaitedThisFrame = true;
            }
            DestroyVGeomTargetBuffers(target.get());
        }
    }

    void SceneRenderer::EnsureVGeomPipelines()
    {
        auto *dm = DeviceManager::GetInstance();
        nri::Device *device = dm ? dm->GetDevice() : nullptr;
        if (!device)
            return;
        const auto &nri = dm->GetCoreInterface();

        if (!m_VirtualGeometryPool)
            m_VirtualGeometryPool = CreateRef<VirtualGeometryPool>();

        if (!m_VGeomSWClearCB) m_VGeomSWClearCB = ConstantBuffer::Create(sizeof(VGeomSWClearCB), true, 16, "VGeom SWClear CB");
        if (!m_VGeomSWCB[0]) m_VGeomSWCB[0] = ConstantBuffer::Create(sizeof(VGeomSWCB), true, 16, "VGeom SW CB P1");
        if (!m_VGeomSWCB[1]) m_VGeomSWCB[1] = ConstantBuffer::Create(sizeof(VGeomSWCB), true, 16, "VGeom SW CB P2");
        if (!m_VGeomMergeCB) m_VGeomMergeCB = ConstantBuffer::Create(sizeof(VGeomScreenSizeCB), true, 16, "VGeom Merge CB");
        if (!m_VGeomNormalPrepassCB) m_VGeomNormalPrepassCB = ConstantBuffer::Create(sizeof(VGeomScreenSizeCB), true, 16, "VGeom NormalPrepass CB");
        if (!m_VGeomResolveCB) m_VGeomResolveCB = ConstantBuffer::Create(sizeof(VGeomScreenSizeCB), true, 16, "VGeom Resolve CB");
        if (!m_VGeomDebugCB) m_VGeomDebugCB = ConstantBuffer::Create(sizeof(VGeomDebugCB), true, 16, "VGeom Debug CB");

        if (!m_VGeomDummySWVisBuffer)
        {
            nri::BufferDesc bd = {};
            bd.size = sizeof(uint64_t);
            bd.usage = nri::BufferUsageBits::SHADER_RESOURCE_STORAGE;
            bd.structureStride = sizeof(uint64_t);
            if (nri.CreateCommittedBuffer(*device, nri::MemoryLocation::DEVICE, 1.0f, bd, m_VGeomDummySWVisBuffer) == nri::Result::SUCCESS && m_VGeomDummySWVisBuffer)
            {
                nri.SetDebugName(m_VGeomDummySWVisBuffer, "[VGeom] Dummy SW VisBuffer 1x");
                nri::BufferViewDesc uavDesc = {};
                uavDesc.buffer = m_VGeomDummySWVisBuffer;
                uavDesc.type = nri::BufferView::STORAGE_STRUCTURED_BUFFER;
                uavDesc.size = sizeof(uint64_t);
                uavDesc.structureStride = sizeof(uint64_t);
                nri.CreateBufferView(uavDesc, m_VGeomDummySWVisUAV);
            }
        }

        if (!m_VGeomSWClearPipeline)
        {
            BindingLayoutDesc layout;
            layout.SetRegisterSpace(0)
                .SetVisibility(nri::StageBits::COMPUTE_SHADER)
                .AddItem(BindingLayoutItem::VolatileConstantBuffer(0))
                .AddItem(BindingLayoutItem::StructuredBufferUAV(0))
                .AddItem(BindingLayoutItem::TextureUAV(1));
            m_VGeomSWClearPipelineLayout = layout.CreatePipelineLayout(nri::StageBits::COMPUTE_SHADER, device);
            Ref<Shader> cs = Shader::Create("resources/shaders/vgeom_sw_clear.compute.hlsl", UMBRA_SHADER_TYPE_COMPUTE, false);
            if (m_VGeomSWClearPipelineLayout && cs && cs->IsValid())
            {
                nri::ComputePipelineDesc desc = {};
                desc.pipelineLayout = m_VGeomSWClearPipelineLayout;
                desc.shader = cs->GetShaderDesc();
                nri.CreateComputePipeline(*device, desc, m_VGeomSWClearPipeline);
            }
        }

        if (!m_VGeomSWPipeline && dm->IsShaderBufferInt64AtomicsSupported())
        {
            BindingLayoutDesc layout;
            layout.SetRegisterSpace(0)
                .SetVisibility(nri::StageBits::COMPUTE_SHADER)
                .AddItem(BindingLayoutItem::VolatileConstantBuffer(0))  // b0: VGeomSWCB
                .AddItem(BindingLayoutItem::VolatileConstantBuffer(1))  // b1: CameraBuffer
                .AddItem(BindingLayoutItem::StructuredBufferSRV(0))     // t0: Objects
                .AddItem(BindingLayoutItem::StructuredBufferSRV(1))     // t1: VisibleSWClusters
                .AddItem(BindingLayoutItem::StructuredBufferSRV(2))     // t2: Clusters
                .AddItem(BindingLayoutItem::StructuredBufferSRV(3))     // t3: VertexPool
                .AddItem(BindingLayoutItem::StructuredBufferSRV(4))     // t4: ClusterVertices
                .AddItem(BindingLayoutItem::StructuredBufferSRV(5))     // t5: ClusterTriangles
                .AddItem(BindingLayoutItem::StructuredBufferSRV(6))     // t6: Pass2SWRemap
                .AddItem(BindingLayoutItem::StructuredBufferUAV(0))     // u0: SWVisBuffer
                .AddItem(BindingLayoutItem::TextureUAV(1));             // u1: Overdraw
            m_VGeomSWPipelineLayout = layout.CreatePipelineLayout(nri::StageBits::COMPUTE_SHADER, device);
            Ref<Shader> cs = Shader::Create("resources/shaders/vgeom_sw.compute.hlsl", UMBRA_SHADER_TYPE_COMPUTE, false);
            if (m_VGeomSWPipelineLayout && cs && cs->IsValid())
            {
                nri::ComputePipelineDesc desc = {};
                desc.pipelineLayout = m_VGeomSWPipelineLayout;
                desc.shader = cs->GetShaderDesc();
                nri.CreateComputePipeline(*device, desc, m_VGeomSWPipeline);
            }
        }

        if (!m_VGeomDebugPipeline)
        {
            BindingLayoutDesc layout;
            layout.SetRegisterSpace(0)
                .SetVisibility(nri::StageBits::COMPUTE_SHADER)
                .AddItem(BindingLayoutItem::VolatileConstantBuffer(0))  // b0: VGeomDebugCB
                .AddItem(BindingLayoutItem::TextureSRV(0))              // t0: VisBuffer
                .AddItem(BindingLayoutItem::TextureSRV(1))              // t1: SceneDepth
                .AddItem(BindingLayoutItem::TextureSRV(2))              // t2: Overdraw
                .AddItem(BindingLayoutItem::StructuredBufferSRV(3))     // t3: VisibleHWClusters
                .AddItem(BindingLayoutItem::StructuredBufferSRV(4))     // t4: VisibleSWClusters
                .AddItem(BindingLayoutItem::StructuredBufferSRV(5))     // t5: Clusters
                .AddItem(BindingLayoutItem::TextureUAV(0));             // u0: OutDebug
            m_VGeomDebugPipelineLayout = layout.CreatePipelineLayout(nri::StageBits::COMPUTE_SHADER, device);
            Ref<Shader> cs = Shader::Create("resources/shaders/vgeom_debug_view.compute.hlsl", UMBRA_SHADER_TYPE_COMPUTE, false);
            if (m_VGeomDebugPipelineLayout && cs && cs->IsValid())
            {
                nri::ComputePipelineDesc desc = {};
                desc.pipelineLayout = m_VGeomDebugPipelineLayout;
                desc.shader = cs->GetShaderDesc();
                nri.CreateComputePipeline(*device, desc, m_VGeomDebugPipeline);
            }
        }
    }

    void SceneRenderer::ShutdownVGeomResources()
    {
        auto *dm = DeviceManager::GetInstance();
        nri::Device *device = dm ? dm->GetDevice() : nullptr;

        m_VGeomBindingSetCache.clear();
        m_VGeomCachedPoolGen = 0u;
        m_VGeomHWPSOCache.clear();
        m_VGeomMergePSOCache.clear();
        m_VGeomNormalPrepassPSOCache.clear();
        m_VGeomResolvePSOCache.clear();

        if (device)
        {
            const auto &nri = dm->GetCoreInterface();
            if (m_VGeomDummySWVisUAV) { nri.DestroyDescriptor(m_VGeomDummySWVisUAV); m_VGeomDummySWVisUAV = nullptr; }
            if (m_VGeomDummySWVisBuffer) { nri.DestroyBuffer(m_VGeomDummySWVisBuffer); m_VGeomDummySWVisBuffer = nullptr; }
            auto destroyPL = [&](nri::PipelineLayout *&pl)
            {
                if (pl) { BindingSet::OnPipelineLayoutDestroyed(pl); nri.DestroyPipelineLayout(pl); pl = nullptr; }
            };
            auto destroyP = [&](nri::Pipeline *&p)
            {
                if (p) { nri.DestroyPipeline(p); p = nullptr; }
            };
            destroyP(m_VGeomSWClearPipeline);
            destroyPL(m_VGeomSWClearPipelineLayout);
            destroyP(m_VGeomSWPipeline);
            destroyPL(m_VGeomSWPipelineLayout);
            destroyP(m_VGeomDebugPipeline);
            destroyPL(m_VGeomDebugPipelineLayout);
            destroyPL(m_VGeomHWPipelineLayout);
            destroyPL(m_VGeomMergePipelineLayout);
            destroyPL(m_VGeomNormalPrepassPipelineLayout);
            destroyPL(m_VGeomResolvePipelineLayout);
        }

        m_VGeomDummyOverdrawTex.reset();
        m_VGeomSWClearCB.reset();
        m_VGeomSWCB[0].reset();
        m_VGeomSWCB[1].reset();
        m_VGeomMergeCB.reset();
        m_VGeomNormalPrepassCB.reset();
        m_VGeomResolveCB.reset();
        m_VGeomDebugCB.reset();

        if (m_VirtualGeometryPool)
        {
            m_VirtualGeometryPool->Shutdown();
            m_VirtualGeometryPool.reset();
        }
        m_VGeomLastCandidateCount = 0u;
    }

    bool SceneRenderer::CollectVirtualGeometryCandidates(
        nri::CommandBuffer *cmd,
        ICamera *camera,
        FrameContext *frameContext,
        uint32_t frameSlot,
        bool markHandledForLegacy,
        std::vector<VirtualClusterCandidateGPU> &outCandidates,
        std::unordered_set<Material *> &uploadedMaterials)
    {
        IGN_PROFILE_FUNCTION();

        outCandidates.clear();
        m_VGeomLastCandidateCount = 0u;
        m_FramePacket.vgeomHandledSubmeshes.assign(m_FramePacket.staticMeshObjectIndices.size(), 0u);
        m_FramePacket.vgeomHandledAllStaticSubmeshes = false;

        if (!cmd || !camera || !frameContext || m_FramePacket.staticMeshes.empty())
            return false;

        EnsureVGeomPipelines();
        if (!m_VirtualGeometryPool)
            return false;

        std::vector<Material_GPUData> materialsThisFrame;
        std::unordered_map<const Material *, uint32_t> materialToIdx;
        materialsThisFrame.reserve(64);

        auto registerMaterial = [&](Material *mat) -> uint32_t
        {
            if (!mat)
                mat = m_RuntimeMaterial.get();
            auto it = materialToIdx.find(mat);
            if (it != materialToIdx.end())
                return it->second;

            if (mat && uploadedMaterials.insert(mat).second)
            {
                mat->UploadToGpu(cmd);
            }
            const uint32_t idx = static_cast<uint32_t>(materialsThisFrame.size());
            materialsThisFrame.push_back(mat ? mat->gpuData : Material_GPUData{});
            materialToIdx.emplace(mat, idx);
            return idx;
        };

        const auto *objArray = reinterpret_cast<const Mesh_GPUData *>(frameContext->objectBuffer.GetMappedMemory());
        const size_t maxObjCount = objArray ? (frameContext->objectBuffer.GetByteSize() / sizeof(Mesh_GPUData)) : 0u;

        const Frustum frustum(camera);
        FramePacket::CullAABBsParallel(frustum, m_FramePacket.staticMeshAABBs, m_FramePacket.visibilityScratch);
        m_FramePacket.stats.visibleStaticMeshes = 0u;
        size_t unhandledCount = 0u;

        for (size_t cIdx = 0; cIdx < m_FramePacket.staticMeshes.size(); ++cIdx)
        {
            const StaticMeshPacketItem &item = m_FramePacket.staticMeshes[cIdx];
            if (!item.mesh || !item.component)
                continue;

            if (!m_FramePacket.visibilityScratch[cIdx])
            {
                if (markHandledForLegacy)
                {
                    const auto &instances = item.mesh->GetMeshInstances();
                    const size_t count = std::min(instances.size(), static_cast<size_t>(item.instanceCount));
                    for (size_t idx = 0; idx < count; ++idx)
                    {
                        const size_t flatSubIdx = item.firstObjectIndexOffset + idx;
                        if (flatSubIdx < m_FramePacket.vgeomHandledSubmeshes.size())
                            m_FramePacket.vgeomHandledSubmeshes[flatSubIdx] = 1u;
                    }
                }
                continue;
            }

            m_FramePacket.stats.visibleStaticMeshes++;

            const auto &instances = item.mesh->GetMeshInstances();
            for (size_t idx = 0; idx < instances.size() && idx < item.instanceCount; ++idx)
            {
                const size_t flatSubIdx = item.firstObjectIndexOffset + idx;
                if (flatSubIdx >= m_FramePacket.staticMeshObjectIndices.size())
                    continue;

                if (item.instanceCount > 1 && flatSubIdx < m_FramePacket.staticSubmeshAABBs.size())
                {
                    if (!frustum.IsAABBVisible(m_FramePacket.staticSubmeshAABBs[flatSubIdx]))
                    {
                        if (markHandledForLegacy)
                            m_FramePacket.vgeomHandledSubmeshes[flatSubIdx] = 1u;
                        continue;
                    }
                }

                auto &meshInstance = instances[idx];
                auto &primitive = meshInstance->GetPrimitive();
                if (!primitive || primitive->vertices.empty() || primitive->indices.size() < 3u)
                    continue;

                const AssetHandle matHandle = item.component->ResolveMaterialHandle(idx, meshInstance->GetMaterialAssetHandle());
                Ref<Material> material = ResolveMeshMaterial(matHandle);
                Material *matPtr = material ? material.get() : m_RuntimeMaterial.get();
                if (!matPtr)
                {
                    ++unhandledCount;
                    continue;
                }

                // Only route standard opaque, front-culled submeshes through VGeom in this pass.
                if (matPtr->GetType() != MaterialType::Opaque || matPtr->GetCullMode() != nri::CullMode::FRONT)
                {
                    ++unhandledCount;
                    continue;
                }

                const uint32_t objectIndex = m_FramePacket.staticMeshObjectIndices[flatSubIdx];
                if (objectIndex >= maxObjCount)
                {
                    ++unhandledCount;
                    continue;
                }

                // Skip negatively-scaled (mirrored winding) instances so backface culling stays exact.
                const glm::mat3 upper3(objArray[objectIndex].transformation);
                if (glm::determinant(upper3) <= 1e-6f)
                {
                    ++unhandledCount;
                    continue;
                }

                if (!m_VirtualGeometryPool->EnsureUploaded(*primitive))
                {
                    ++unhandledCount;
                    continue;
                }

                const uint32_t matIndex = registerMaterial(matPtr);
                if (uploadedMaterials.contains(matPtr) &&
                    (matPtr->baseColorTextureHandle != AssetHandle(0)
                     || matPtr->normalTextureHandle != AssetHandle(0)
                     || matPtr->metallicTextureHandle != AssetHandle(0)
                     || matPtr->roughnessTextureHandle != AssetHandle(0)))
                {
                    const AABB *subAABBPtr = (flatSubIdx < m_FramePacket.staticSubmeshAABBs.size())
                        ? &m_FramePacket.staticSubmeshAABBs[flatSubIdx]
                        : nullptr;
                    const AABB &bounds = subAABBPtr ? *subAABBPtr : m_FramePacket.staticMeshAABBs[cIdx];
                    const glm::vec3 subCenter = subAABBPtr ? subAABBPtr->GetCenter() : glm::vec3(item.worldMatrix[3]);
                    const float camDist = glm::length(subCenter - camera->position);
                    const float boundRadius = std::max(0.1f, glm::length(bounds.max - bounds.min) * 0.5f);
                    const float projScaleY = std::max(0.1f, std::abs(m_FramePacket.projection[1][1]));
                    const float screenCoverage = glm::clamp((boundRadius * projScaleY) / std::max(camDist, 0.1f), 0.01f, 1.0f);
                    const AssetHandle texHandles[4] = {
                        matPtr->baseColorTextureHandle,
                        matPtr->normalTextureHandle,
                        matPtr->metallicTextureHandle,
                        matPtr->roughnessTextureHandle
                    };
                    for (AssetHandle th : texHandles)
                    {
                        if (th != AssetHandle(0))
                        {
                            if (Ref<Texture> tex = ResolveAsset<Texture>(th))
                                TextureStreamer::RequestTexture(tex, camDist, screenCoverage);
                        }
                    }
                }

                const VirtualGeometryRange &r = primitive->vgeomRange;
                for (uint32_t k = 0; k < r.clusterCount; ++k)
                {
                    VirtualClusterCandidateGPU cand{};
                    cand.objectIndex = objectIndex;
                    cand.clusterIndex = r.firstCluster + k;
                    cand.materialIndex = matIndex;
                    cand.flags = 0u;
                    outCandidates.push_back(cand);
                }

                if (markHandledForLegacy)
                {
                    m_FramePacket.vgeomHandledSubmeshes[flatSubIdx] = 1u;
                }
            }
        }

        if (outCandidates.empty())
            return false;

        if (markHandledForLegacy)
        {
            m_FramePacket.vgeomHandledAllStaticSubmeshes = (unhandledCount == 0u);
        }

        m_VirtualGeometryPool->FlushUploads(cmd, frameSlot);
        m_VirtualGeometryPool->UpdateMaterialBuffer(frameSlot, materialsThisFrame);
        m_VGeomLastCandidateCount = static_cast<uint32_t>(outCandidates.size());
        return true;
    }

    bool SceneRenderer::RunVGeomCullAndRasterPass(
        nri::CommandBuffer *cmd,
        ICamera *camera,
        FrameContext *frameContext,
        CameraRenderTarget *target,
        const std::vector<VirtualClusterCandidateGPU> &candidates,
        uint32_t frameSlot,
        bool enableSWRaster,
        bool trackOverdraw,
        bool allowTwoPassHiZ)
    {
        IGN_PROFILE_FUNCTION();

        if (!cmd || !camera || !frameContext || !target || !target->vgeomVisRT || !target->vgeomVisTex
            || !m_ActiveGPUCuller || !m_VirtualGeometryPool || candidates.empty())
        {
            return false;
        }

        EnsureVGeomPipelines();
        if (!m_VGeomDummyOverdrawTex)
            return false;

        const auto &nri = DeviceManager::GetInstance()->GetCoreInterface();
        const uint32_t width = target->vgeomVisRT->GetWidth();
        const uint32_t height = target->vgeomVisRT->GetHeight();
        const uint64_t poolGen = m_VirtualGeometryPool->GetPoolGeneration();

        const bool useSW = enableSWRaster
            && m_VGeomSWPipeline && m_VGeomSWClearPipeline
            && target->vgeomSWVisBuffer && target->vgeomSWVisUAV && target->vgeomSWVisSRV
            && sceneRenderSettings.vgeomSWMaxRectPx > 0.0f;

        const bool useOverdraw = trackOverdraw && target->vgeomOverdrawTex != nullptr;
        Ref<Texture> overdrawTex = useOverdraw ? target->vgeomOverdrawTex : m_VGeomDummyOverdrawTex;

        const Frustum frustum(camera);
        VGeomCullParams cullParams{};
        const auto &planes = frustum.GetPlanes();
        for (int i = 0; i < 6; ++i)
            cullParams.frustumPlanes[i] = planes[i];
        cullParams.viewProj = m_FramePacket.viewProjection;
        cullParams.cameraPosAndProjScaleY = glm::vec4(
            camera->position,
            std::abs(m_FramePacket.projection[1][1]) * static_cast<float>(height) * 0.5f);
        cullParams.hizSize = glm::uvec2(width, height);
        cullParams.hizBias = 0.002f;
        cullParams.errorThresholdPx = glm::clamp(sceneRenderSettings.vgeomErrorThresholdPx, 0.1f, 16.0f);
        cullParams.swMaxRectPx = useSW ? glm::clamp(sceneRenderSettings.vgeomSWMaxRectPx, 0.0f, 128.0f) : 0.0f;
        cullParams.enableConeCull = sceneRenderSettings.vgeomEnableConeCull ? 1u : 0u;
        cullParams.enableSWRaster = useSW ? 1u : 0u;
        cullParams.twoPassHiZ = (allowTwoPassHiZ && sceneRenderSettings.vgeomTwoPassHiZ) ? 1u : 0u;

        const bool useHiZPass1 = sceneRenderSettings.vgeomEnableHiZ && target->vgeomPrevHiZValid && m_ActiveGPUCuller->GetHiZTexture() != nullptr;

        // 1. Pass 1 Compute Cluster Cull
        if (!m_ActiveGPUCuller->CullVirtualGeometryPass1(
                cmd, frameSlot, cullParams, candidates,
                m_VirtualGeometryPool->GetClusterHeaderPoolSRV(),
                frameContext->objectBuffer.GetDescriptor(),
                poolGen, useHiZPass1))
        {
            return false;
        }

        // Helper to build/cache HW Indirect PSO for vgeomVisRT
        auto getHWPSO = [&](RenderTarget *fb) -> Ref<GraphicsPipeline>
        {
            const FramebufferKey key = MakeFramebufferKey(fb, nri::FillMode::SOLID, nri::CullMode::FRONT);
            if (auto it = m_VGeomHWPSOCache.find(key); it != m_VGeomHWPSOCache.end())
                return it->second;

            BindingLayoutDesc layout;
            layout.SetRegisterSpace(0)
                .SetVisibility(nri::StageBits::ALL)
                .AddItem(BindingLayoutItem::PushConstants(0, sizeof(VGeomHWPush)))
                .AddItem(BindingLayoutItem::VolatileConstantBuffer(1))     // b1: Camera
                .AddItem(BindingLayoutItem::StructuredBufferSRV(2))        // t2: Objects
                .AddItem(BindingLayoutItem::StructuredBufferSRV(3))        // t3: VisibleHWClusters
                .AddItem(BindingLayoutItem::StructuredBufferSRV(4))        // t4: Clusters
                .AddItem(BindingLayoutItem::StructuredBufferSRV(5))        // t5: VertexPool
                .AddItem(BindingLayoutItem::StructuredBufferSRV(6))        // t6: ClusterVertices
                .AddItem(BindingLayoutItem::StructuredBufferSRV(7))        // t7: ClusterTriangles
                .AddItem(BindingLayoutItem::StructuredBufferSRV(8))        // t8: Pass2HWRemap
                .AddItem(BindingLayoutItem::TextureUAV(0));                // u0: Overdraw

            GraphicsPipelineParams params;
            params.enableBlend = false;
            params.enableDepthTest = true;
            params.enableDepthWrite = true;
            params.enableDepthStencil = false;
            params.depthFunc = nri::CompareOp::LESS_EQUAL;
            params.fillMode = nri::FillMode::SOLID;
            params.cullMode = nri::CullMode::FRONT;

            Ref<Shader> vs = Shader::Create("resources/shaders/vgeom_hw.vertex.hlsl", UMBRA_SHADER_TYPE_VERTEX, false);
            Ref<Shader> ps = Shader::Create("resources/shaders/vgeom_hw.pixel.hlsl", UMBRA_SHADER_TYPE_PIXEL, false);
            Ref<GraphicsPipeline> pso = CreateNoVertexInputPipeline("VGeom HW Indirect", { vs, ps }, { layout }, fb, params);
            if (pso)
            {
                m_VGeomHWPSOCache.emplace(key, pso);
            }
            return pso;
        };

        auto getMergePSO = [&](RenderTarget *fb) -> Ref<GraphicsPipeline>
        {
            const FramebufferKey key = MakeFramebufferKey(fb, nri::FillMode::SOLID, nri::CullMode::NONE);
            if (auto it = m_VGeomMergePSOCache.find(key); it != m_VGeomMergePSOCache.end())
                return it->second;

            BindingLayoutDesc layout;
            layout.SetRegisterSpace(0)
                .SetVisibility(nri::StageBits::FRAGMENT_SHADER)
                .AddItem(BindingLayoutItem::VolatileConstantBuffer(0))
                .AddItem(BindingLayoutItem::StructuredBufferSRV(0));

            GraphicsPipelineParams params;
            params.enableBlend = false;
            params.enableDepthTest = true;
            params.enableDepthWrite = true;
            params.enableDepthStencil = false;
            params.depthFunc = nri::CompareOp::LESS;
            params.fillMode = nri::FillMode::SOLID;
            params.cullMode = nri::CullMode::NONE;

            Ref<Shader> vs = Shader::Create("resources/shaders/vgeom_merge_vis.vertex.hlsl", UMBRA_SHADER_TYPE_VERTEX, false);
            Ref<Shader> ps = Shader::Create("resources/shaders/vgeom_merge_vis.pixel.hlsl", UMBRA_SHADER_TYPE_PIXEL, false);
            Ref<GraphicsPipeline> pso = CreateNoVertexInputPipeline("VGeom Merge SW Vis", { vs, ps }, { layout }, fb, params);
            if (pso)
            {
                m_VGeomMergePSOCache.emplace(key, pso);
            }
            return pso;
        };

        RenderTarget *visFB = target->vgeomVisRT->GetFramebuffer();
        Ref<GraphicsPipeline> hwPSO = getHWPSO(visFB);
        if (!hwPSO || !hwPSO->GetHandle())
            return false;

        // Unified clear for SW 64-bit visibility buffer and/or overdraw texture before Pass 1.
        if ((useSW || useOverdraw) && m_VGeomSWClearPipeline && m_VGeomSWClearPipelineLayout)
        {
            nri::Buffer *clearBuf = useSW ? target->vgeomSWVisBuffer : m_VGeomDummySWVisBuffer;
            nri::Descriptor *clearUAV = useSW ? target->vgeomSWVisUAV : m_VGeomDummySWVisUAV;
            if (clearBuf && clearUAV)
            {
                if (useOverdraw)
                {
                    TransitionTextureIfNeeded(cmd, overdrawTex, nri::Layout::SHADER_RESOURCE_STORAGE, nri::AccessBits::SHADER_RESOURCE_STORAGE, nri::StageBits::COMPUTE_SHADER);
                }
                TransitionBufferBarrier(cmd, clearBuf,
                    nri::AccessBits::NONE, nri::StageBits::ALL,
                    nri::AccessBits::SHADER_RESOURCE_STORAGE, nri::StageBits::COMPUTE_SHADER);

                VGeomSWClearCB ccb{};
                ccb.screenSize = { width, height };
                ccb.clearSW = useSW ? 1u : 0u;
                ccb.clearOverdraw = useOverdraw ? 1u : 0u;
                m_VGeomSWClearCB->SetData(&ccb, sizeof(ccb));

                BindingSetDesc bsDesc;
                bsDesc.AddItem(BindingSetItem::ConstantBuffer(0, m_VGeomSWClearCB->GetDescriptor()));
                bsDesc.AddItem(BindingSetItem::StructuredBufferUAV(0, clearUAV));
                bsDesc.AddItem(BindingSetItem::TextureUAV(1, overdrawTex->GetStorageView(0)));
                Ref<BindingSet> bs = GetOrCreateVGeomBindingSet(bsDesc, m_VGeomSWClearPipelineLayout, 0, "VGeom Clear BS");
                if (bs && bs->GetHandle())
                {
                    nri.CmdSetPipelineLayout(*cmd, nri::BindPoint::COMPUTE, *m_VGeomSWClearPipelineLayout);
                    nri.CmdSetPipeline(*cmd, *m_VGeomSWClearPipeline);
                    nri::SetDescriptorSetDesc sd = { 0, bs->GetHandle(), nri::BindPoint::COMPUTE };
                    nri.CmdSetDescriptorSet(*cmd, sd);
                    nri.CmdDispatch(*cmd, { (width + 7u) / 8u, (height + 7u) / 8u, 1u });
                }
            }
        }

        // Helper to execute one raster wave (HW Indirect + optional SW Compute + SV_Depth Merge)
        auto executeRasterWave = [&](bool isPass2, bool clearTargets)
        {
            nri::Descriptor *hwVisSRV = m_ActiveGPUCuller->GetVGeomVisibleHWClustersSRV(frameSlot);
            nri::Descriptor *swVisSRV = m_ActiveGPUCuller->GetVGeomVisibleSWClustersSRV(frameSlot);
            nri::Descriptor *hwRemapSRV = m_ActiveGPUCuller->GetVGeomPass2HWRemapSRV(frameSlot);
            nri::Descriptor *swRemapSRV = m_ActiveGPUCuller->GetVGeomPass2SWRemapSRV(frameSlot);
            nri::Buffer *hwArgsBuf = m_ActiveGPUCuller->GetVGeomHWDrawArgsBuffer(frameSlot);
            nri::Buffer *swArgsBuf = m_ActiveGPUCuller->GetVGeomSWDispatchArgsBuffer(frameSlot);

            // Ensure overdraw UAV is ready for HW fragment shader writes
            if (useOverdraw)
            {
                TransitionTextureIfNeeded(cmd, overdrawTex, nri::Layout::SHADER_RESOURCE_STORAGE, nri::AccessBits::SHADER_RESOURCE_STORAGE, nri::StageBits::FRAGMENT_SHADER | nri::StageBits::COMPUTE_SHADER);
            }

            // A) HW Indirect Rasterization
            BindingSetDesc hwBsDesc;
            hwBsDesc.AddItem(BindingSetItem::ConstantBuffer(1, frameContext->cameraBuffer.GetDescriptor()));
            hwBsDesc.AddItem(BindingSetItem::StructuredBufferSRV(2, frameContext->objectBuffer.GetDescriptor()));
            hwBsDesc.AddItem(BindingSetItem::StructuredBufferSRV(3, hwVisSRV));
            hwBsDesc.AddItem(BindingSetItem::StructuredBufferSRV(4, m_VirtualGeometryPool->GetClusterHeaderPoolSRV()));
            hwBsDesc.AddItem(BindingSetItem::StructuredBufferSRV(5, m_VirtualGeometryPool->GetVertexPoolSRV()));
            hwBsDesc.AddItem(BindingSetItem::StructuredBufferSRV(6, m_VirtualGeometryPool->GetClusterVertexPoolSRV()));
            hwBsDesc.AddItem(BindingSetItem::StructuredBufferSRV(7, m_VirtualGeometryPool->GetClusterTrianglePoolSRV()));
            hwBsDesc.AddItem(BindingSetItem::StructuredBufferSRV(8, hwRemapSRV));
            hwBsDesc.AddItem(BindingSetItem::TextureUAV(0, overdrawTex->GetStorageView(0)));
            Ref<BindingSet> hwBS = GetOrCreateVGeomBindingSet(hwBsDesc, hwPSO->GetPipelineLayout(), 0, "VGeom HW Set0");
            if (hwBS && hwBS->GetHandle())
            {
                if (clearTargets)
                {
                    visFB->SetClearColorAttachmentUint(0u, 0);
                    visFB->SetClearDepthAttachment(1.0f, 0);
                }
                visFB->BeginRendering(cmd, clearTargets, clearTargets);
                nri.CmdSetPipelineLayout(*cmd, nri::BindPoint::GRAPHICS, *hwPSO->GetPipelineLayout());
                nri.CmdSetPipeline(*cmd, *hwPSO->GetHandle());
                nri::SetDescriptorSetDesc sd = { 0, hwBS->GetHandle(), nri::BindPoint::GRAPHICS };
                nri.CmdSetDescriptorSet(*cmd, sd);

                VGeomHWPush push{ isPass2 ? 1u : 0u, useOverdraw ? 1u : 0u };
                nri::SetRootConstantsDesc rc = {};
                rc.rootConstantIndex = 0;
                rc.data = &push;
                rc.size = sizeof(push);
                rc.bindPoint = nri::BindPoint::GRAPHICS;
                nri.CmdSetRootConstants(*cmd, rc);

                const uint64_t argOffset = isPass2 ? sizeof(DrawIndirectCmd) : 0ull;
                nri.CmdDrawIndirect(*cmd, *hwArgsBuf, argOffset, 1, sizeof(DrawIndirectCmd), nullptr, 0);
                visFB->EndRendering(cmd, false);

                Renderer::Stats.drawCallCount++;
            }

            // B) SW Compute Rasterizer + Fullscreen SV_Depth Merge
            if (useSW)
            {
                if (isPass2)
                {
                    TransitionBufferBarrier(cmd, target->vgeomSWVisBuffer,
                        nri::AccessBits::SHADER_RESOURCE, nri::StageBits::FRAGMENT_SHADER,
                        nri::AccessBits::SHADER_RESOURCE_STORAGE, nri::StageBits::COMPUTE_SHADER);
                }
                else
                {
                    // Clear -> SW raster UAV-to-UAV hazard barrier.
                    TransitionBufferBarrier(cmd, target->vgeomSWVisBuffer,
                        nri::AccessBits::SHADER_RESOURCE_STORAGE, nri::StageBits::COMPUTE_SHADER,
                        nri::AccessBits::SHADER_RESOURCE_STORAGE, nri::StageBits::COMPUTE_SHADER);
                }

                const uint32_t cbIdx = isPass2 ? 1u : 0u;
                VGeomSWCB swcb{};
                swcb.screenSize = { width, height };
                swcb.useRemap = isPass2 ? 1u : 0u;
                swcb.trackOverdraw = useOverdraw ? 1u : 0u;
                m_VGeomSWCB[cbIdx]->SetData(&swcb, sizeof(swcb));

                BindingSetDesc swDesc;
                swDesc.AddItem(BindingSetItem::ConstantBuffer(0, m_VGeomSWCB[cbIdx]->GetDescriptor()));
                swDesc.AddItem(BindingSetItem::ConstantBuffer(1, frameContext->cameraBuffer.GetDescriptor()));
                swDesc.AddItem(BindingSetItem::StructuredBufferSRV(0, frameContext->objectBuffer.GetDescriptor()));
                swDesc.AddItem(BindingSetItem::StructuredBufferSRV(1, swVisSRV));
                swDesc.AddItem(BindingSetItem::StructuredBufferSRV(2, m_VirtualGeometryPool->GetClusterHeaderPoolSRV()));
                swDesc.AddItem(BindingSetItem::StructuredBufferSRV(3, m_VirtualGeometryPool->GetVertexPoolSRV()));
                swDesc.AddItem(BindingSetItem::StructuredBufferSRV(4, m_VirtualGeometryPool->GetClusterVertexPoolSRV()));
                swDesc.AddItem(BindingSetItem::StructuredBufferSRV(5, m_VirtualGeometryPool->GetClusterTrianglePoolSRV()));
                swDesc.AddItem(BindingSetItem::StructuredBufferSRV(6, swRemapSRV));
                swDesc.AddItem(BindingSetItem::StructuredBufferUAV(0, target->vgeomSWVisUAV));
                swDesc.AddItem(BindingSetItem::TextureUAV(1, overdrawTex->GetStorageView(0)));
                Ref<BindingSet> swBS = GetOrCreateVGeomBindingSet(swDesc, m_VGeomSWPipelineLayout, 0, isPass2 ? "VGeom SW P2" : "VGeom SW P1");
                if (swBS && swBS->GetHandle())
                {
                    nri.CmdSetPipelineLayout(*cmd, nri::BindPoint::COMPUTE, *m_VGeomSWPipelineLayout);
                    nri.CmdSetPipeline(*cmd, *m_VGeomSWPipeline);
                    nri::SetDescriptorSetDesc sd = { 0, swBS->GetHandle(), nri::BindPoint::COMPUTE };
                    nri.CmdSetDescriptorSet(*cmd, sd);

                    const uint64_t argOffset = isPass2 ? sizeof(DispatchIndirectCmd) : 0ull;
                    nri.CmdDispatchIndirect(*cmd, *swArgsBuf, argOffset);
                }

                TransitionBufferBarrier(cmd, target->vgeomSWVisBuffer,
                    nri::AccessBits::SHADER_RESOURCE_STORAGE, nri::StageBits::COMPUTE_SHADER,
                    nri::AccessBits::SHADER_RESOURCE, nri::StageBits::FRAGMENT_SHADER);

                Ref<GraphicsPipeline> mergePSO = getMergePSO(visFB);
                if (mergePSO && mergePSO->GetHandle())
                {
                    VGeomScreenSizeCB mcb{ { width, height }, { 0u, 0u } };
                    m_VGeomMergeCB->SetData(&mcb, sizeof(mcb));
                    BindingSetDesc mDesc;
                    mDesc.AddItem(BindingSetItem::ConstantBuffer(0, m_VGeomMergeCB->GetDescriptor()));
                    mDesc.AddItem(BindingSetItem::StructuredBufferSRV(0, target->vgeomSWVisSRV));
                    Ref<BindingSet> mBS = GetOrCreateVGeomBindingSet(mDesc, mergePSO->GetPipelineLayout(), 0, "VGeom Merge BS");
                    if (mBS && mBS->GetHandle())
                    {
                        InsertAttachmentToAttachmentBarrier(cmd, visFB, true, true);
                        visFB->BeginRendering(cmd, false, false);
                        nri.CmdSetPipelineLayout(*cmd, nri::BindPoint::GRAPHICS, *mergePSO->GetPipelineLayout());
                        nri.CmdSetPipeline(*cmd, *mergePSO->GetHandle());
                        nri::SetDescriptorSetDesc sd = { 0, mBS->GetHandle(), nri::BindPoint::GRAPHICS };
                        nri.CmdSetDescriptorSet(*cmd, sd);
                        nri::DrawDesc draw = {};
                        draw.vertexNum = 3;
                        draw.instanceNum = 1;
                        nri.CmdDraw(*cmd, draw);
                        visFB->EndRendering(cmd, false);
                    }
                }
            }
        };

        // Execute Pass 1
        executeRasterWave(false, true);

        // Execute Pass 2 (Two-Pass Hi-Z disocclusion fix)
        if (cullParams.twoPassHiZ != 0u && useHiZPass1)
        {
            Ref<Texture> depthTex = visFB->GetDepthAttachment();
            if (depthTex && depthTex->GetHandle())
            {
                TransitionTextureIfNeeded(cmd, depthTex, nri::Layout::SHADER_RESOURCE, nri::AccessBits::SHADER_RESOURCE, nri::StageBits::COMPUTE_SHADER, true);
                if (m_ActiveGPUCuller->BuildHiZMaxPyramid(cmd, depthTex))
                {
                    if (m_ActiveGPUCuller->CullVirtualGeometryPass2(
                            cmd, frameSlot, cullParams,
                            m_VirtualGeometryPool->GetClusterHeaderPoolSRV(),
                            frameContext->objectBuffer.GetDescriptor(),
                            poolGen))
                    {
                        InsertAttachmentToAttachmentBarrier(cmd, visFB, true, false);
                        executeRasterWave(true, false);
                    }
                }
            }
        }

        // Transition visBuffer, depth, and optional overdraw tex to SHADER_RESOURCE for normal prepass / resolve / debug view.
        TransitionTextureIfNeeded(cmd, target->vgeomVisTex, nri::Layout::SHADER_RESOURCE, nri::AccessBits::SHADER_RESOURCE, nri::StageBits::FRAGMENT_SHADER | nri::StageBits::COMPUTE_SHADER);
        if (Ref<Texture> depthTex = visFB->GetDepthAttachment())
        {
            TransitionTextureIfNeeded(cmd, depthTex, nri::Layout::SHADER_RESOURCE, nri::AccessBits::SHADER_RESOURCE, nri::StageBits::FRAGMENT_SHADER | nri::StageBits::COMPUTE_SHADER, true);
        }
        if (useOverdraw)
        {
            TransitionTextureIfNeeded(cmd, overdrawTex, nri::Layout::SHADER_RESOURCE, nri::AccessBits::SHADER_RESOURCE, nri::StageBits::COMPUTE_SHADER);
        }
        return true;
    }

    void SceneRenderer::RunVGeomNormalPrepass(
        nri::CommandBuffer *cmd,
        FrameContext *frameContext,
        CameraRenderTarget *target,
        RenderTarget *depthPrepassFB,
        uint32_t frameSlot)
    {
        IGN_PROFILE_FUNCTION();

        if (!cmd || !frameContext || !target || !depthPrepassFB || !target->vgeomVisTex || !m_ActiveGPUCuller || !m_VirtualGeometryPool)
            return;

        const FramebufferKey key = MakeFramebufferKey(depthPrepassFB, nri::FillMode::SOLID, nri::CullMode::NONE);
        Ref<GraphicsPipeline> pso;
        if (auto it = m_VGeomNormalPrepassPSOCache.find(key); it != m_VGeomNormalPrepassPSOCache.end())
        {
            pso = it->second;
        }
        else
        {
            BindingLayoutDesc layout;
            layout.SetRegisterSpace(0)
                .SetVisibility(nri::StageBits::FRAGMENT_SHADER)
                .AddItem(BindingLayoutItem::VolatileConstantBuffer(0)) // b0: ScreenSize
                .AddItem(BindingLayoutItem::VolatileConstantBuffer(1)) // b1: Camera
                .AddItem(BindingLayoutItem::TextureSRV(0))             // t0: VisBuffer
                .AddItem(BindingLayoutItem::StructuredBufferSRV(1))    // t1: Objects
                .AddItem(BindingLayoutItem::StructuredBufferSRV(2))    // t2: VisibleHW
                .AddItem(BindingLayoutItem::StructuredBufferSRV(3))    // t3: VisibleSW
                .AddItem(BindingLayoutItem::StructuredBufferSRV(4))    // t4: Clusters
                .AddItem(BindingLayoutItem::StructuredBufferSRV(5))    // t5: Vertices
                .AddItem(BindingLayoutItem::StructuredBufferSRV(6))    // t6: ClusterVertices
                .AddItem(BindingLayoutItem::StructuredBufferSRV(7));   // t7: ClusterTriangles

            GraphicsPipelineParams params;
            params.enableBlend = false;
            params.enableDepthTest = false;
            params.enableDepthWrite = false;
            params.enableDepthStencil = false;
            params.fillMode = nri::FillMode::SOLID;
            params.cullMode = nri::CullMode::NONE;

            Ref<Shader> vs = Shader::Create("resources/shaders/vgeom_merge_vis.vertex.hlsl", UMBRA_SHADER_TYPE_VERTEX, false);
            Ref<Shader> ps = Shader::Create("resources/shaders/vgeom_normal_prepass.pixel.hlsl", UMBRA_SHADER_TYPE_PIXEL, false);
            pso = CreateNoVertexInputPipeline("VGeom Normal Prepass", { vs, ps }, { layout }, depthPrepassFB, params);
            if (pso)
                m_VGeomNormalPrepassPSOCache.emplace(key, pso);
        }

        if (!pso || !pso->GetHandle())
            return;

        const auto &nri = DeviceManager::GetInstance()->GetCoreInterface();
        TransitionTextureIfNeeded(cmd, target->vgeomVisTex, nri::Layout::SHADER_RESOURCE, nri::AccessBits::SHADER_RESOURCE, nri::StageBits::FRAGMENT_SHADER);

        VGeomScreenSizeCB cb{ { depthPrepassFB->GetWidth(), depthPrepassFB->GetHeight() }, { 0u, 0u } };
        m_VGeomNormalPrepassCB->SetData(&cb, sizeof(cb));

        BindingSetDesc bsDesc;
        bsDesc.AddItem(BindingSetItem::ConstantBuffer(0, m_VGeomNormalPrepassCB->GetDescriptor()));
        bsDesc.AddItem(BindingSetItem::ConstantBuffer(1, frameContext->cameraBuffer.GetDescriptor()));
        bsDesc.AddItem(BindingSetItem::TextureSRV(0, target->vgeomVisTex->GetShaderResourceView()));
        bsDesc.AddItem(BindingSetItem::StructuredBufferSRV(1, frameContext->objectBuffer.GetDescriptor()));
        bsDesc.AddItem(BindingSetItem::StructuredBufferSRV(2, m_ActiveGPUCuller->GetVGeomVisibleHWClustersSRV(frameSlot)));
        bsDesc.AddItem(BindingSetItem::StructuredBufferSRV(3, m_ActiveGPUCuller->GetVGeomVisibleSWClustersSRV(frameSlot)));
        bsDesc.AddItem(BindingSetItem::StructuredBufferSRV(4, m_VirtualGeometryPool->GetClusterHeaderPoolSRV()));
        bsDesc.AddItem(BindingSetItem::StructuredBufferSRV(5, m_VirtualGeometryPool->GetVertexPoolSRV()));
        bsDesc.AddItem(BindingSetItem::StructuredBufferSRV(6, m_VirtualGeometryPool->GetClusterVertexPoolSRV()));
        bsDesc.AddItem(BindingSetItem::StructuredBufferSRV(7, m_VirtualGeometryPool->GetClusterTrianglePoolSRV()));
        Ref<BindingSet> bs = GetOrCreateVGeomBindingSet(bsDesc, pso->GetPipelineLayout(), 0, "VGeom NormalPrepass BS");
        if (!bs || !bs->GetHandle())
            return;

        depthPrepassFB->SetClearColorAttachmentFloat(glm::vec4(0.0f), 0);
        depthPrepassFB->BeginRendering(cmd, true, false);
        nri.CmdSetPipelineLayout(*cmd, nri::BindPoint::GRAPHICS, *pso->GetPipelineLayout());
        nri.CmdSetPipeline(*cmd, *pso->GetHandle());
        nri::SetDescriptorSetDesc sd = { 0, bs->GetHandle(), nri::BindPoint::GRAPHICS };
        nri.CmdSetDescriptorSet(*cmd, sd);
        nri::DrawDesc draw = {};
        draw.vertexNum = 3;
        draw.instanceNum = 1;
        nri.CmdDraw(*cmd, draw);
        depthPrepassFB->EndRendering(cmd, false);
        InsertAttachmentToAttachmentBarrier(cmd, depthPrepassFB, true, false);
    }

    void SceneRenderer::RunVGeomResolvePass(
        nri::CommandBuffer *cmd,
        FrameContext *frameContext,
        CameraRenderTarget *target,
        RenderTarget *sceneFB,
        uint32_t frameSlot,
        bool clearColor)
    {
        IGN_PROFILE_FUNCTION();

        if (!cmd || !frameContext || !target || !sceneFB || !target->vgeomVisTex || !m_ActiveGPUCuller || !m_VirtualGeometryPool)
            return;

        const FramebufferKey key = MakeFramebufferKey(sceneFB, nri::FillMode::SOLID, nri::CullMode::NONE);
        Ref<GraphicsPipeline> pso;
        if (auto it = m_VGeomResolvePSOCache.find(key); it != m_VGeomResolvePSOCache.end())
        {
            pso = it->second;
        }
        else
        {
            BindingLayoutDesc set1Layout;
            set1Layout.SetRegisterSpace(1)
                .SetVisibility(nri::StageBits::FRAGMENT_SHADER)
                .AddItem(BindingLayoutItem::VolatileConstantBuffer(0)) // b0: ScreenSize
                .AddItem(BindingLayoutItem::TextureSRV(0))             // t0: VisBuffer
                .AddItem(BindingLayoutItem::StructuredBufferSRV(1))    // t1: VisibleHW
                .AddItem(BindingLayoutItem::StructuredBufferSRV(2))    // t2: VisibleSW
                .AddItem(BindingLayoutItem::StructuredBufferSRV(3))    // t3: Clusters
                .AddItem(BindingLayoutItem::StructuredBufferSRV(4))    // t4: Vertices
                .AddItem(BindingLayoutItem::StructuredBufferSRV(5))    // t5: ClusterVertices
                .AddItem(BindingLayoutItem::StructuredBufferSRV(6))    // t6: ClusterTriangles
                .AddItem(BindingLayoutItem::StructuredBufferSRV(7))    // t7: Materials
                .AddItem(BindingLayoutItem::TextureSRV(8))             // t8: EnvironmentMap
                .AddItem(BindingLayoutItem::TextureSRV(9))             // t9: ShadowMap
                .AddItem(BindingLayoutItem::Sampler(0))                // s0: sampler0
                .AddItem(BindingLayoutItem::Sampler(1));               // s1: shadowSampler

            GraphicsPipelineParams params;
            params.enableBlend = false;
            params.enableDepthTest = false;
            params.enableDepthWrite = false;
            params.enableDepthStencil = false;
            params.fillMode = nri::FillMode::SOLID;
            params.cullMode = nri::CullMode::NONE;

            Ref<Shader> vs = Shader::Create("resources/shaders/vgeom_merge_vis.vertex.hlsl", UMBRA_SHADER_TYPE_VERTEX, false);
            Ref<Shader> ps = Shader::Create("resources/shaders/vgeom_resolve.pixel.hlsl", UMBRA_SHADER_TYPE_PIXEL, false);
            pso = CreateNoVertexInputPipeline("VGeom OpenPBR Resolve", { vs, ps },
                { Renderer::GetBindingLayout(EBindingLayout::MESH_STATIC), set1Layout, BindlessSystem::GetBindingLayout() },
                sceneFB, params);
            if (pso)
                m_VGeomResolvePSOCache.emplace(key, pso);
        }

        if (!pso || !pso->GetHandle() || !frameContext->staticMeshBindingSet)
            return;

        if (m_RuntimeMaterial)
            m_RuntimeMaterial->UpdateBindingSet(GetEnvironmentMapColorTexture(), GetCascadedShadowMapDepthTexture());

        Ref<Texture> envTex = GetEnvironmentMapColorTexture();
        if (!envTex || !envTex->GetShaderResourceView())
            envTex = Renderer::GetWhiteTexture();
        Ref<Texture> shadowTex = GetCascadedShadowMapDepthTexture();
        if (!shadowTex || !shadowTex->GetShaderResourceView())
            shadowTex = Renderer::GetWhiteTexture();

        nri::Descriptor *sampler0 = (m_RuntimeMaterial && m_RuntimeMaterial->sampler) ? m_RuntimeMaterial->sampler : m_CompositeSampler;
        nri::Descriptor *shadowSampler = (shadowTex && shadowTex->GetSampler()) ? shadowTex->GetSampler() : sampler0;
        if (!sampler0 || !shadowSampler)
            return;

        const auto &nri = DeviceManager::GetInstance()->GetCoreInterface();
        TransitionTextureIfNeeded(cmd, target->vgeomVisTex, nri::Layout::SHADER_RESOURCE, nri::AccessBits::SHADER_RESOURCE, nri::StageBits::FRAGMENT_SHADER);

        VGeomScreenSizeCB cb{ { sceneFB->GetWidth(), sceneFB->GetHeight() }, { 0u, 0u } };
        m_VGeomResolveCB->SetData(&cb, sizeof(cb));

        BindingSetDesc set1Desc;
        set1Desc.AddItem(BindingSetItem::ConstantBuffer(0, m_VGeomResolveCB->GetDescriptor()));
        set1Desc.AddItem(BindingSetItem::TextureSRV(0, target->vgeomVisTex->GetShaderResourceView()));
        set1Desc.AddItem(BindingSetItem::StructuredBufferSRV(1, m_ActiveGPUCuller->GetVGeomVisibleHWClustersSRV(frameSlot)));
        set1Desc.AddItem(BindingSetItem::StructuredBufferSRV(2, m_ActiveGPUCuller->GetVGeomVisibleSWClustersSRV(frameSlot)));
        set1Desc.AddItem(BindingSetItem::StructuredBufferSRV(3, m_VirtualGeometryPool->GetClusterHeaderPoolSRV()));
        set1Desc.AddItem(BindingSetItem::StructuredBufferSRV(4, m_VirtualGeometryPool->GetVertexPoolSRV()));
        set1Desc.AddItem(BindingSetItem::StructuredBufferSRV(5, m_VirtualGeometryPool->GetClusterVertexPoolSRV()));
        set1Desc.AddItem(BindingSetItem::StructuredBufferSRV(6, m_VirtualGeometryPool->GetClusterTrianglePoolSRV()));
        set1Desc.AddItem(BindingSetItem::StructuredBufferSRV(7, m_VirtualGeometryPool->GetMaterialPoolSRV(frameSlot)));
        set1Desc.AddItem(BindingSetItem::TextureSRV(8, envTex->GetShaderResourceView()));
        set1Desc.AddItem(BindingSetItem::TextureSRV(9, shadowTex->GetShaderResourceView()));
        set1Desc.AddItem(BindingSetItem::Sampler(0, sampler0));
        set1Desc.AddItem(BindingSetItem::Sampler(1, shadowSampler));
        Ref<BindingSet> set1BS = GetOrCreateVGeomBindingSet(set1Desc, pso->GetPipelineLayout(), 1, "VGeom Resolve Set1");
        if (!set1BS || !set1BS->GetHandle())
            return;

        if (!sceneFB->IsRendering())
        {
            sceneFB->BeginRendering(cmd, clearColor, false);
        }

        nri.CmdSetPipelineLayout(*cmd, nri::BindPoint::GRAPHICS, *pso->GetPipelineLayout());
        nri.CmdSetPipeline(*cmd, *pso->GetHandle());
        nri::SetDescriptorSetDesc sd0 = { 0, frameContext->staticMeshBindingSet->GetHandle(), nri::BindPoint::GRAPHICS };
        nri::SetDescriptorSetDesc sd1 = { 1, set1BS->GetHandle(), nri::BindPoint::GRAPHICS };
        nri::SetDescriptorSetDesc sd2 = { 2, BindlessSystem::GetDescriptorSet(), nri::BindPoint::GRAPHICS };
        nri.CmdSetDescriptorSet(*cmd, sd0);
        nri.CmdSetDescriptorSet(*cmd, sd1);
        nri.CmdSetDescriptorSet(*cmd, sd2);

        nri::DrawDesc draw = {};
        draw.vertexNum = 3;
        draw.instanceNum = 1;
        nri.CmdDraw(*cmd, draw);

        Renderer::Stats.drawCallCount++;
        sceneFB->EndRendering(cmd, false);
        InsertAttachmentToAttachmentBarrier(cmd, sceneFB, true, false);
    }

    void SceneRenderer::RunVGeomDebugView(
        nri::CommandBuffer *cmd,
        CameraRenderTarget *target,
        const Ref<Texture> &outTexture,
        uint32_t frameSlot,
        bool hasOverdrawTex)
    {
        IGN_PROFILE_FUNCTION();

        if (!cmd || !target || !target->vgeomVisTex || !target->vgeomVisRT || !outTexture || !outTexture->GetHandle()
            || !m_ActiveGPUCuller || !m_VirtualGeometryPool)
        {
            return;
        }

        EnsureVGeomPipelines();
        if (!m_VGeomDebugPipeline || !m_VGeomDebugPipelineLayout)
            return;

        Ref<Texture> depthTex = target->vgeomVisRT->GetDepthAttachment();
        if (!depthTex)
            depthTex = Renderer::GetWhiteTexture();
        Ref<Texture> overdrawTex = (hasOverdrawTex && target->vgeomOverdrawTex) ? target->vgeomOverdrawTex : m_VGeomDummyOverdrawTex;

        TransitionTextureIfNeeded(cmd, target->vgeomVisTex, nri::Layout::SHADER_RESOURCE, nri::AccessBits::SHADER_RESOURCE, nri::StageBits::COMPUTE_SHADER);
        TransitionTextureIfNeeded(cmd, depthTex, nri::Layout::SHADER_RESOURCE, nri::AccessBits::SHADER_RESOURCE, nri::StageBits::COMPUTE_SHADER, depthTex->GetFormat() == nri::Format::D32_SFLOAT_S8_UINT || depthTex->GetFormat() == nri::Format::D24_UNORM_S8_UINT);
        TransitionTextureIfNeeded(cmd, overdrawTex, nri::Layout::SHADER_RESOURCE, nri::AccessBits::SHADER_RESOURCE, nri::StageBits::COMPUTE_SHADER);
        TransitionTextureIfNeeded(cmd, outTexture, nri::Layout::SHADER_RESOURCE_STORAGE, nri::AccessBits::SHADER_RESOURCE_STORAGE, nri::StageBits::COMPUTE_SHADER);

        const uint32_t outW = static_cast<uint32_t>(std::max(1, outTexture->GetWidth()));
        const uint32_t outH = static_cast<uint32_t>(std::max(1, outTexture->GetHeight()));

        VGeomDebugCB cb{};
        cb.outputSize = { outW, outH };
        cb.renderMode = m_SceneGPUData.renderMode;
        cb.maxLodLevel = 8u;
        cb.overdrawScale = glm::clamp(sceneRenderSettings.vgeomOverdrawScale, 1.0f, 128.0f);
        cb.hasOverdrawTex = (hasOverdrawTex && target->vgeomOverdrawTex) ? 1u : 0u;
        m_VGeomDebugCB->SetData(&cb, sizeof(cb));

        BindingSetDesc bsDesc;
        bsDesc.AddItem(BindingSetItem::ConstantBuffer(0, m_VGeomDebugCB->GetDescriptor()));
        bsDesc.AddItem(BindingSetItem::TextureSRV(0, target->vgeomVisTex->GetShaderResourceView()));
        bsDesc.AddItem(BindingSetItem::TextureSRV(1, depthTex->GetShaderResourceView()));
        bsDesc.AddItem(BindingSetItem::TextureSRV(2, overdrawTex->GetShaderResourceView()));
        bsDesc.AddItem(BindingSetItem::StructuredBufferSRV(3, m_ActiveGPUCuller->GetVGeomVisibleHWClustersSRV(frameSlot)));
        bsDesc.AddItem(BindingSetItem::StructuredBufferSRV(4, m_ActiveGPUCuller->GetVGeomVisibleSWClustersSRV(frameSlot)));
        bsDesc.AddItem(BindingSetItem::StructuredBufferSRV(5, m_VirtualGeometryPool->GetClusterHeaderPoolSRV()));
        bsDesc.AddItem(BindingSetItem::TextureUAV(0, outTexture->GetStorageView(0)));
        Ref<BindingSet> bs = GetOrCreateVGeomBindingSet(bsDesc, m_VGeomDebugPipelineLayout, 0, "VGeom DebugView BS");
        if (!bs || !bs->GetHandle())
            return;

        const auto &nri = DeviceManager::GetInstance()->GetCoreInterface();
        nri.CmdSetPipelineLayout(*cmd, nri::BindPoint::COMPUTE, *m_VGeomDebugPipelineLayout);
        nri.CmdSetPipeline(*cmd, *m_VGeomDebugPipeline);
        nri::SetDescriptorSetDesc sd = { 0, bs->GetHandle(), nri::BindPoint::COMPUTE };
        nri.CmdSetDescriptorSet(*cmd, sd);
        nri.CmdDispatch(*cmd, { (outW + 7u) / 8u, (outH + 7u) / 8u, 1u });
    }
}
