// Copyright (c) 2026 Evangelion Manuhutu

#include "ignite_pch.hpp"
#include "render_graph.hpp"

#include "ignite/core/device/device_manager.hpp"
#include "ignite/core/profiler/profiler.hpp"

#include <algorithm>
#include <queue>
#include <unordered_set>

namespace ignite
{
    namespace
    {
        inline void HashCombine(size_t &seed, size_t v) noexcept
        {
            seed ^= v + 0x9e3779b97f4a7c15ull + (seed << 6) + (seed >> 2);
        }

        bool IsDepthStencilFormat(nri::Format format)
        {
            switch (format)
            {
            case nri::Format::D16_UNORM:
            case nri::Format::D32_SFLOAT:
            case nri::Format::D24_UNORM_S8_UINT:
            case nri::Format::D32_SFLOAT_S8_UINT:
                return true;
            default:
                return false;
            }
        }

        bool HasStencilComponent(nri::Format format)
        {
            return format == nri::Format::D24_UNORM_S8_UINT || format == nri::Format::D32_SFLOAT_S8_UINT;
        }

        nri::PlaneBits GetTexturePlanes(nri::Format format)
        {
            if (IsDepthStencilFormat(format))
            {
                return HasStencilComponent(format)
                    ? (nri::PlaneBits::DEPTH | nri::PlaneBits::STENCIL)
                    : nri::PlaneBits::DEPTH;
            }
            return nri::PlaneBits::ALL;
        }

        bool IsWriteAccess(nri::AccessBits access)
        {
            constexpr nri::AccessBits kWriteMask =
                nri::AccessBits::COLOR_ATTACHMENT |
                nri::AccessBits::DEPTH_STENCIL_ATTACHMENT_WRITE |
                nri::AccessBits::SHADER_RESOURCE_STORAGE |
                nri::AccessBits::COPY_DESTINATION |
                nri::AccessBits::RESOLVE_DESTINATION;
            return (access & kWriteMask);
        }

        bool HasDeviceForGpuCreate()
        {
            DeviceManager *dm = DeviceManager::GetInstance();
            return dm != nullptr && dm->GetDevice() != nullptr;
        }
    }

    size_t RGTextureDescHash::operator()(const RGTextureDesc &d) const noexcept
    {
        size_t h = 0;
        HashCombine(h, std::hash<uint32_t>{}(d.width));
        HashCombine(h, std::hash<uint32_t>{}(d.height));
        HashCombine(h, std::hash<uint32_t>{}(d.depth));
        HashCombine(h, std::hash<uint32_t>{}(d.mipLevels));
        HashCombine(h, std::hash<uint32_t>{}(d.arraySize));
        HashCombine(h, std::hash<uint32_t>{}(d.sampleCount));
        HashCombine(h, std::hash<uint32_t>{}(static_cast<uint32_t>(d.format)));
        HashCombine(h, std::hash<bool>{}(d.isRenderTarget));
        HashCombine(h, std::hash<bool>{}(d.isUAV));
        HashCombine(h, std::hash<bool>{}(d.linearFiltering));
        return h;
    }

    size_t RGBufferDescHash::operator()(const RGBufferDesc &d) const noexcept
    {
        size_t h = 0;
        HashCombine(h, std::hash<uint64_t>{}(d.size));
        HashCombine(h, std::hash<uint32_t>{}(static_cast<uint32_t>(d.usage)));
        HashCombine(h, std::hash<uint32_t>{}(d.structureStride));
        return h;
    }

    size_t RenderGraphResourcePool::TransientRTKeyHash::operator()(const TransientRTKey &k) const noexcept
    {
        size_t h = std::hash<const void *>{}(k.color);
        HashCombine(h, std::hash<const void *>{}(k.depth));
        return h;
    }

    void RGPassBuilder::AddTextureAccess(RGTextureHandle handle, nri::Layout layout, nri::AccessBits access, nri::StageBits stages, bool isWrite, bool manageBarrier)
    {
        if (!handle.IsValid())
            return;

        for (auto &existing : m_TextureAccesses)
        {
            if (existing.handle == handle && existing.layout == layout && existing.manageBarrier == manageBarrier)
            {
                existing.access = existing.access | access;
                existing.stages = existing.stages | stages;
                existing.isWrite = existing.isWrite || isWrite;
                return;
            }
        }

        m_TextureAccesses.push_back({ handle, layout, access, stages, isWrite, manageBarrier });
    }

    void RGPassBuilder::ReadTexture(RGTextureHandle handle, nri::StageBits stages)
    {
        AddTextureAccess(handle, nri::Layout::SHADER_RESOURCE, nri::AccessBits::SHADER_RESOURCE, stages, false, true);
    }

    void RGPassBuilder::ReadDepthTexture(RGTextureHandle handle, nri::StageBits stages)
    {
        AddTextureAccess(handle, nri::Layout::SHADER_RESOURCE, nri::AccessBits::SHADER_RESOURCE, stages, false, true);
    }

    void RGPassBuilder::WriteStorageTexture(RGTextureHandle handle, nri::StageBits stages)
    {
        AddTextureAccess(handle, nri::Layout::SHADER_RESOURCE_STORAGE, nri::AccessBits::SHADER_RESOURCE_STORAGE, stages, true, true);
    }

    void RGPassBuilder::WriteColor(RGTextureHandle handle)
    {
        AddTextureAccess(handle, nri::Layout::COLOR_ATTACHMENT, nri::AccessBits::COLOR_ATTACHMENT, nri::StageBits::COLOR_ATTACHMENT, true, true);
    }

    void RGPassBuilder::WriteDepth(RGTextureHandle handle)
    {
        AddTextureAccess(handle, nri::Layout::DEPTH_STENCIL_ATTACHMENT,
            nri::AccessBits::DEPTH_STENCIL_ATTACHMENT_READ | nri::AccessBits::DEPTH_STENCIL_ATTACHMENT_WRITE,
            nri::StageBits::DEPTH_STENCIL_ATTACHMENT, true, true);
    }

    void RGPassBuilder::ReadDepthAttachment(RGTextureHandle handle)
    {
        AddTextureAccess(handle, nri::Layout::DEPTH_STENCIL_ATTACHMENT,
            nri::AccessBits::DEPTH_STENCIL_ATTACHMENT_READ,
            nri::StageBits::DEPTH_STENCIL_ATTACHMENT, false, true);
    }

    void RGPassBuilder::CopySource(RGTextureHandle handle)
    {
        AddTextureAccess(handle, nri::Layout::COPY_SOURCE, nri::AccessBits::COPY_SOURCE, nri::StageBits::COPY, false, true);
    }

    void RGPassBuilder::CopyDest(RGTextureHandle handle)
    {
        AddTextureAccess(handle, nri::Layout::COPY_DESTINATION, nri::AccessBits::COPY_DESTINATION, nri::StageBits::COPY, true, true);
    }

    void RGPassBuilder::ResolveSource(RGTextureHandle handle)
    {
        AddTextureAccess(handle, nri::Layout::RESOLVE_SOURCE, nri::AccessBits::RESOLVE_SOURCE, nri::StageBits::RESOLVE, false, true);
    }

    void RGPassBuilder::ResolveDest(RGTextureHandle handle)
    {
        AddTextureAccess(handle, nri::Layout::RESOLVE_DESTINATION, nri::AccessBits::RESOLVE_DESTINATION, nri::StageBits::RESOLVE, true, true);
    }

    void RGPassBuilder::ProduceExternalTexture(RGTextureHandle handle)
    {
        AddTextureAccess(handle, nri::Layout::SHADER_RESOURCE, nri::AccessBits::SHADER_RESOURCE, nri::StageBits::ALL, true, false);
    }

    void RGPassBuilder::ReadBuffer(RGBufferHandle handle, nri::AccessBits access, nri::StageBits stages)
    {
        if (!handle.IsValid())
            return;
        m_BufferAccesses.push_back({ handle, access, stages, false });
    }

    void RGPassBuilder::WriteBuffer(RGBufferHandle handle, nri::AccessBits access, nri::StageBits stages)
    {
        if (!handle.IsValid())
            return;
        m_BufferAccesses.push_back({ handle, access, stages, true });
    }

    Ref<Texture> RGPassResources::GetTexture(RGTextureHandle handle) const
    {
        return m_Graph.GetTexture(handle);
    }

    nri::Buffer *RGPassResources::GetBuffer(RGBufferHandle handle) const
    {
        return m_Graph.GetBuffer(handle);
    }

    bool RenderGraphResourcePool::BeginFrame(uint32_t maxUnusedFrames)
    {
        ++m_FrameIndex;

        for (auto &entry : m_TexturePool)
        {
            entry.inUseInCurrentGraph = false;
        }
        for (auto &entry : m_BufferPool)
        {
            entry.inUseInCurrentGraph = false;
        }

        bool evicted = false;
        std::vector<const Texture *> evictedTextures;

        for (auto it = m_TexturePool.begin(); it != m_TexturePool.end();)
        {
            if (m_FrameIndex > it->lastUsedFrame && (m_FrameIndex - it->lastUsedFrame) > maxUnusedFrames)
            {
                if (it->texture)
                {
                    evictedTextures.push_back(it->texture.get());
                }
                it = m_TexturePool.erase(it);
                evicted = true;
            }
            else
            {
                ++it;
            }
        }

        for (auto it = m_RenderTargetCache.begin(); it != m_RenderTargetCache.end();)
        {
            bool refsEvictedTex = std::find(evictedTextures.begin(), evictedTextures.end(), it->first.color) != evictedTextures.end()
                || (it->first.depth && std::find(evictedTextures.begin(), evictedTextures.end(), it->first.depth) != evictedTextures.end());
            bool expired = m_FrameIndex > it->second.lastUsedFrame && (m_FrameIndex - it->second.lastUsedFrame) > maxUnusedFrames;
            if (refsEvictedTex || expired)
            {
                it = m_RenderTargetCache.erase(it);
                evicted = true;
            }
            else
            {
                ++it;
            }
        }

        DeviceManager *dm = DeviceManager::GetInstance();
        for (auto it = m_BufferPool.begin(); it != m_BufferPool.end();)
        {
            if (m_FrameIndex > it->lastUsedFrame && (m_FrameIndex - it->lastUsedFrame) > maxUnusedFrames)
            {
                if (it->buffer && dm && dm->GetDevice())
                {
                    dm->GetCoreInterface().DestroyBuffer(it->buffer);
                }
                it = m_BufferPool.erase(it);
                evicted = true;
            }
            else
            {
                ++it;
            }
        }

        return evicted;
    }

    void RenderGraphResourcePool::Clear()
    {
        DeviceManager *dm = DeviceManager::GetInstance();
        for (auto &entry : m_BufferPool)
        {
            if (entry.buffer && dm && dm->GetDevice())
            {
                dm->GetCoreInterface().DestroyBuffer(entry.buffer);
            }
        }
        m_BufferPool.clear();
        m_RenderTargetCache.clear();
        m_TexturePool.clear();
    }

    Ref<Texture> RenderGraphResourcePool::AcquireTexture(const RGTextureDesc &desc, const std::string &debugName, bool &outReused, bool headless)
    {
        for (auto &entry : m_TexturePool)
        {
            if (!entry.inUseInCurrentGraph && entry.desc == desc && entry.texture)
            {
                entry.inUseInCurrentGraph = true;
                entry.lastUsedFrame = m_FrameIndex;
                outReused = true;
                return entry.texture;
            }
        }

        TextureCreateInfo ci = {};
        ci.width = std::max(1u, desc.width);
        ci.height = std::max(1u, desc.height);
        ci.depth = std::max(1u, desc.depth);
        ci.mipLevels = std::max(1u, desc.mipLevels);
        ci.arraySize = std::max(1u, desc.arraySize);
        ci.sampleCount = std::max(1u, desc.sampleCount);
        ci.format = desc.format;
        ci.isRenderTarget = desc.isRenderTarget;
        ci.isUAV = desc.isUAV;
        ci.samplerLinearFiltering = desc.linearFiltering;
        ci.deferGpuCreate = headless || !HasDeviceForGpuCreate();
        ci.initialLayout = nri::Layout::UNDEFINED;
        ci.initialAccess = nri::AccessBits::NONE;
        ci.initialStages = nri::StageBits::NONE;
        ci.keepInitialState = true;

        Ref<Texture> tex = Texture::Create(ci, debugName);
        if (tex && ci.deferGpuCreate)
        {
            tex->SetCurrentState(nri::Layout::UNDEFINED, nri::AccessBits::NONE, nri::StageBits::NONE);
        }

        PooledTextureEntry entry;
        entry.desc = desc;
        entry.texture = tex;
        entry.lastUsedFrame = m_FrameIndex;
        entry.inUseInCurrentGraph = true;
        m_TexturePool.push_back(std::move(entry));

        outReused = false;
        return tex;
    }

    void RenderGraphResourcePool::ReleaseTextureForAliasing(const RGTextureDesc &desc, const Ref<Texture> &texture)
    {
        if (!texture)
            return;

        for (auto &entry : m_TexturePool)
        {
            if (entry.texture.get() == texture.get() && entry.desc == desc)
            {
                entry.inUseInCurrentGraph = false;
                return;
            }
        }
    }

    void RenderGraphResourcePool::EndGraphCompilation()
    {
        for (auto &entry : m_TexturePool)
        {
            entry.inUseInCurrentGraph = false;
        }
        for (auto &entry : m_BufferPool)
        {
            entry.inUseInCurrentGraph = false;
        }
    }

    nri::Buffer *RenderGraphResourcePool::AcquireTransientBuffer(const RGBufferDesc &desc, const std::string &debugName, bool &outReused, bool headless)
    {
        for (auto &entry : m_BufferPool)
        {
            if (!entry.inUseInCurrentGraph && entry.desc == desc)
            {
                entry.inUseInCurrentGraph = true;
                entry.lastUsedFrame = m_FrameIndex;
                outReused = true;
                return entry.buffer;
            }
        }

        nri::Buffer *buf = nullptr;
        DeviceManager *dm = DeviceManager::GetInstance();
        if (!headless && dm && dm->GetDevice() && desc.size > 0)
        {
            nri::BufferDesc nriDesc = {};
            nriDesc.size = desc.size;
            nriDesc.usage = desc.usage;
            nriDesc.structureStride = desc.structureStride;
            const auto &nri = dm->GetCoreInterface();
            if (nri.CreateCommittedBuffer(*dm->GetDevice(), nri::MemoryLocation::DEVICE, 1.0f, nriDesc, buf) == nri::Result::SUCCESS && buf)
            {
                if (!debugName.empty())
                    nri.SetDebugName(reinterpret_cast<nri::Object *>(buf), debugName.c_str());
            }
            else
            {
                buf = nullptr;
            }
        }

        PooledBufferEntry entry;
        entry.desc = desc;
        entry.buffer = buf;
        entry.lastUsedFrame = m_FrameIndex;
        entry.inUseInCurrentGraph = true;
        m_BufferPool.push_back(std::move(entry));

        outReused = false;
        return buf;
    }

    void RenderGraphResourcePool::ReleaseBufferForAliasing(const RGBufferDesc &desc, nri::Buffer *buffer)
    {
        for (auto &entry : m_BufferPool)
        {
            if (entry.buffer == buffer && entry.desc == desc)
            {
                entry.inUseInCurrentGraph = false;
                return;
            }
        }
    }

    Ref<RenderTarget> RenderGraphResourcePool::AcquireTransientRenderTarget(const Ref<Texture> &colorTex, const Ref<Texture> &depthTex, const std::string &debugName)
    {
        if (!colorTex && !depthTex)
            return nullptr;

        TransientRTKey key{ colorTex.get(), depthTex.get() };
        if (auto it = m_RenderTargetCache.find(key); it != m_RenderTargetCache.end())
        {
            it->second.lastUsedFrame = m_FrameIndex;
            return it->second.rt;
        }

        RenderTargetCreateInfo ci = {};
        if (colorTex)
        {
            ci.width = std::max(1, colorTex->GetWidth());
            ci.height = std::max(1, colorTex->GetHeight());
            ci.sampleCount = std::max(1u, colorTex->GetCreateInfo().sampleCount);
            ci.attachments.push_back(FramebufferAttachments{
                debugName + " Color",
                colorTex->GetFormat(),
                nri::Layout::COLOR_ATTACHMENT
            });
            ci.colorAttachmentOverrides.push_back(colorTex);
        }
        if (depthTex)
        {
            if (!colorTex)
            {
                ci.width = std::max(1, depthTex->GetWidth());
                ci.height = std::max(1, depthTex->GetHeight());
                ci.sampleCount = std::max(1u, depthTex->GetCreateInfo().sampleCount);
            }
            ci.attachments.push_back(FramebufferAttachments{
                debugName + " Depth",
                depthTex->GetFormat(),
                nri::Layout::DEPTH_STENCIL_ATTACHMENT
            });
            ci.depthAttachmentOverride = depthTex;
        }

        Ref<RenderTarget> rt = RenderTarget::Create(ci, debugName);
        m_RenderTargetCache.emplace(key, PooledRTEntry{ rt, m_FrameIndex });
        return rt;
    }

    void RenderGraph::Reset()
    {
        DeviceManager *dm = DeviceManager::GetInstance();
        if (dm && dm->GetDevice())
        {
            for (nri::Buffer *buf : m_OwnedUnpooledBuffers)
            {
                if (buf)
                    dm->GetCoreInterface().DestroyBuffer(buf);
            }
        }
        m_OwnedUnpooledBuffers.clear();
        m_Textures.clear();
        m_Buffers.clear();
        m_Passes.clear();
        m_Stats = {};
        m_Compiled = false;
    }

    RGTextureHandle RenderGraph::ImportTexture(const std::string &name, const Ref<Texture> &texture)
    {
        RGTextureHandle handle{ static_cast<uint32_t>(m_Textures.size()) };
        TextureNode node;
        node.name = name;
        node.texture = texture;
        node.imported = true;
        if (texture)
        {
            const auto &ci = texture->GetCreateInfo();
            node.desc.width = ci.width;
            node.desc.height = ci.height;
            node.desc.depth = ci.depth;
            node.desc.mipLevels = ci.mipLevels;
            node.desc.arraySize = ci.arraySize;
            node.desc.sampleCount = ci.sampleCount;
            node.desc.format = ci.format;
            node.desc.isRenderTarget = ci.isRenderTarget;
            node.desc.isUAV = ci.isUAV;
            node.desc.linearFiltering = ci.samplerLinearFiltering;
        }
        m_Textures.push_back(std::move(node));
        return handle;
    }

    RGTextureHandle RenderGraph::CreateTexture(const std::string &name, const RGTextureDesc &desc)
    {
        RGTextureHandle handle{ static_cast<uint32_t>(m_Textures.size()) };
        TextureNode node;
        node.name = name;
        node.desc = desc;
        node.imported = false;
        m_Textures.push_back(std::move(node));
        return handle;
    }

    RGBufferHandle RenderGraph::ImportBuffer(const std::string &name, nri::Buffer *buffer, nri::AccessBits initialAccess, nri::StageBits initialStages)
    {
        RGBufferHandle handle{ static_cast<uint32_t>(m_Buffers.size()) };
        BufferNode node;
        node.name = name;
        node.buffer = buffer;
        node.imported = true;
        node.currentAccess = initialAccess;
        node.currentStages = initialStages;
        m_Buffers.push_back(std::move(node));
        return handle;
    }

    RGBufferHandle RenderGraph::CreateBuffer(const std::string &name, const RGBufferDesc &desc)
    {
        RGBufferHandle handle{ static_cast<uint32_t>(m_Buffers.size()) };
        BufferNode node;
        node.name = name;
        node.desc = desc;
        node.buffer = nullptr;
        node.imported = false;
        node.currentAccess = nri::AccessBits::NONE;
        node.currentStages = nri::StageBits::NONE;
        m_Buffers.push_back(std::move(node));
        return handle;
    }

    void RenderGraph::MarkOutput(RGTextureHandle handle)
    {
        if (handle.IsValid() && handle.index < m_Textures.size())
        {
            m_Textures[handle.index].isOutput = true;
        }
    }

    uint32_t RenderGraph::AddPass(const std::string &name, RGPassType type,
        const std::function<void(RGPassBuilder &)> &setup,
        PassExecuteFn execute)
    {
        RGPassBuilder builder;
        if (setup)
        {
            setup(builder);
        }

        uint32_t passIndex = static_cast<uint32_t>(m_Passes.size());
        PassNode pass;
        pass.name = name;
        pass.type = type;
        pass.originalIndex = passIndex;
        pass.textureAccesses = std::move(builder.m_TextureAccesses);
        pass.bufferAccesses = std::move(builder.m_BufferAccesses);
        pass.hasSideEffects = builder.m_HasSideEffects;
        pass.useAsyncCompute = builder.m_UseAsyncCompute;
        pass.timerZone = builder.m_TimerZone;
        pass.execute = std::move(execute);
        m_Passes.push_back(std::move(pass));
        return passIndex;
    }

    void RenderGraph::Compile(RenderGraphResourcePool *pool)
    {
        IGN_PROFILE_FUNCTION();

        m_Stats = {};
        m_Stats.totalPasses = static_cast<uint32_t>(m_Passes.size());
        m_Compiled = true;

        if (m_Passes.empty())
        {
            if (pool)
                pool->EndGraphCompilation();
            return;
        }

        const uint32_t invalidPass = std::numeric_limits<uint32_t>::max();
        std::vector<uint32_t> lastTexWriter(m_Textures.size(), invalidPass);
        std::vector<uint32_t> lastBufWriter(m_Buffers.size(), invalidPass);

        for (uint32_t passIdx = 0; passIdx < m_Passes.size(); ++passIdx)
        {
            auto &pass = m_Passes[passIdx];
            pass.producers.clear();
            pass.culled = false;

            for (const auto &acc : pass.textureAccesses)
            {
                if (!acc.handle.IsValid() || acc.handle.index >= m_Textures.size())
                    continue;
                uint32_t writer = lastTexWriter[acc.handle.index];
                if (writer != invalidPass && writer != passIdx)
                {
                    if (std::find(pass.producers.begin(), pass.producers.end(), writer) == pass.producers.end())
                        pass.producers.push_back(writer);
                }
            }
            for (const auto &acc : pass.bufferAccesses)
            {
                if (!acc.handle.IsValid() || acc.handle.index >= m_Buffers.size())
                    continue;
                uint32_t writer = lastBufWriter[acc.handle.index];
                if (writer != invalidPass && writer != passIdx)
                {
                    if (std::find(pass.producers.begin(), pass.producers.end(), writer) == pass.producers.end())
                        pass.producers.push_back(writer);
                }
            }

            // Update last writers after reading producers so intra-pass read+write doesn't self-edge.
            for (const auto &acc : pass.textureAccesses)
            {
                if (acc.isWrite && acc.handle.IsValid() && acc.handle.index < m_Textures.size())
                    lastTexWriter[acc.handle.index] = passIdx;
            }
            for (const auto &acc : pass.bufferAccesses)
            {
                if (acc.isWrite && acc.handle.IsValid() && acc.handle.index < m_Buffers.size())
                    lastBufWriter[acc.handle.index] = passIdx;
            }
        }

        // Deterministic Kahn topological sort preserving declaration order as tie-breaker.
        {
            const uint32_t n = static_cast<uint32_t>(m_Passes.size());
            std::vector<std::vector<uint32_t>> consumers(n);
            std::vector<uint32_t> inDegree(n, 0);
            for (uint32_t p = 0; p < n; ++p)
            {
                for (uint32_t prod : m_Passes[p].producers)
                {
                    consumers[prod].push_back(p);
                    ++inDegree[p];
                }
            }

            std::priority_queue<uint32_t, std::vector<uint32_t>, std::greater<uint32_t>> ready;
            for (uint32_t p = 0; p < n; ++p)
            {
                if (inDegree[p] == 0)
                    ready.push(p);
            }

            std::vector<uint32_t> sortedOrder;
            sortedOrder.reserve(n);
            while (!ready.empty())
            {
                const uint32_t cur = ready.top();
                ready.pop();
                sortedOrder.push_back(cur);
                for (uint32_t cons : consumers[cur])
                {
                    if (--inDegree[cons] == 0)
                        ready.push(cons);
                }
            }

            if (sortedOrder.size() == n)
            {
                std::vector<uint32_t> oldToNew(n, 0);
                for (uint32_t i = 0; i < n; ++i)
                    oldToNew[sortedOrder[i]] = i;

                std::vector<PassNode> sortedPasses;
                sortedPasses.reserve(n);
                for (uint32_t i = 0; i < n; ++i)
                {
                    PassNode p = std::move(m_Passes[sortedOrder[i]]);
                    for (uint32_t &prod : p.producers)
                        prod = oldToNew[prod];
                    sortedPasses.push_back(std::move(p));
                }
                m_Passes = std::move(sortedPasses);
            }
        }

        // Backward reachability from output-writing passes and side-effect passes.
        std::vector<bool> alive(m_Passes.size(), false);
        std::queue<uint32_t> q;

        for (uint32_t passIdx = 0; passIdx < m_Passes.size(); ++passIdx)
        {
            const auto &pass = m_Passes[passIdx];
            bool seedsGraph = pass.hasSideEffects;
            if (!seedsGraph)
            {
                for (const auto &acc : pass.textureAccesses)
                {
                    if (acc.isWrite && acc.handle.IsValid() && acc.handle.index < m_Textures.size())
                    {
                        if (m_Textures[acc.handle.index].isOutput || m_Textures[acc.handle.index].imported)
                        {
                            seedsGraph = true;
                            break;
                        }
                    }
                }
            }

            if (seedsGraph)
            {
                alive[passIdx] = true;
                q.push(passIdx);
            }
        }

        while (!q.empty())
        {
            uint32_t cur = q.front();
            q.pop();
            for (uint32_t prod : m_Passes[cur].producers)
            {
                if (!alive[prod])
                {
                    alive[prod] = true;
                    q.push(prod);
                }
            }
        }

        for (uint32_t passIdx = 0; passIdx < m_Passes.size(); ++passIdx)
        {
            m_Passes[passIdx].culled = !alive[passIdx];
            if (m_Passes[passIdx].culled)
                ++m_Stats.culledPasses;
            else
            {
                ++m_Stats.executedPasses;
                if (m_Passes[passIdx].useAsyncCompute)
                    ++m_Stats.asyncComputePasses;
            }
        }

        // Compute transient texture and buffer lifetimes over non-culled passes.
        for (auto &tex : m_Textures)
        {
            tex.firstPass = invalidPass;
            tex.lastPass = 0;
        }
        for (auto &buf : m_Buffers)
        {
            buf.firstPass = invalidPass;
            buf.lastPass = 0;
        }

        for (uint32_t passIdx = 0; passIdx < m_Passes.size(); ++passIdx)
        {
            if (m_Passes[passIdx].culled)
                continue;
            for (const auto &acc : m_Passes[passIdx].textureAccesses)
            {
                if (!acc.handle.IsValid() || acc.handle.index >= m_Textures.size())
                    continue;
                auto &tex = m_Textures[acc.handle.index];
                if (tex.firstPass == invalidPass)
                    tex.firstPass = passIdx;
                tex.lastPass = passIdx;
            }
            for (const auto &acc : m_Passes[passIdx].bufferAccesses)
            {
                if (!acc.handle.IsValid() || acc.handle.index >= m_Buffers.size())
                    continue;
                auto &buf = m_Buffers[acc.handle.index];
                if (buf.firstPass == invalidPass)
                    buf.firstPass = passIdx;
                buf.lastPass = passIdx;
            }
        }

        // Allocate & alias transient textures in pass execution order.
        const bool headless = !HasDeviceForGpuCreate();
        std::vector<uint32_t> activeTransientIndices;
        std::unordered_set<const Texture *> previouslyUsedThisFrame;

        for (uint32_t passIdx = 0; passIdx < m_Passes.size(); ++passIdx)
        {
            if (m_Passes[passIdx].culled)
                continue;

            for (uint32_t texIdx = 0; texIdx < m_Textures.size(); ++texIdx)
            {
                auto &tex = m_Textures[texIdx];
                if (tex.imported || tex.firstPass != passIdx)
                    continue;

                ++m_Stats.transientTextures;
                if (pool)
                {
                    bool reused = false;
                    tex.texture = pool->AcquireTexture(tex.desc, tex.name, reused, headless);
                    if (reused)
                    {
                        if (previouslyUsedThisFrame.count(tex.texture.get()) > 0)
                            ++m_Stats.aliasedTransientReuses;
                        else
                            ++m_Stats.pooledTransientAllocations;
                    }
                    if (tex.texture)
                        previouslyUsedThisFrame.insert(tex.texture.get());
                }
                else
                {
                    TextureCreateInfo ci = {};
                    ci.width = std::max(1u, tex.desc.width);
                    ci.height = std::max(1u, tex.desc.height);
                    ci.depth = std::max(1u, tex.desc.depth);
                    ci.mipLevels = std::max(1u, tex.desc.mipLevels);
                    ci.arraySize = std::max(1u, tex.desc.arraySize);
                    ci.sampleCount = std::max(1u, tex.desc.sampleCount);
                    ci.format = tex.desc.format;
                    ci.isRenderTarget = tex.desc.isRenderTarget;
                    ci.isUAV = tex.desc.isUAV;
                    ci.samplerLinearFiltering = tex.desc.linearFiltering;
                    ci.deferGpuCreate = headless;
                    ci.initialLayout = nri::Layout::UNDEFINED;
                    ci.initialAccess = nri::AccessBits::NONE;
                    ci.initialStages = nri::StageBits::NONE;
                    ci.keepInitialState = true;
                    tex.texture = Texture::Create(ci, tex.name);
                    if (tex.texture && ci.deferGpuCreate)
                    {
                        tex.texture->SetCurrentState(nri::Layout::UNDEFINED, nri::AccessBits::NONE, nri::StageBits::NONE);
                    }
                }
                activeTransientIndices.push_back(texIdx);
            }

            if (pool)
            {
                for (auto it = activeTransientIndices.begin(); it != activeTransientIndices.end();)
                {
                    uint32_t texIdx = *it;
                    if (m_Textures[texIdx].lastPass <= passIdx)
                    {
                        pool->ReleaseTextureForAliasing(m_Textures[texIdx].desc, m_Textures[texIdx].texture);
                        it = activeTransientIndices.erase(it);
                    }
                    else
                    {
                        ++it;
                    }
                }
            }
        }

        // Allocate & alias transient buffers in pass execution order.
        std::vector<uint32_t> activeTransientBuffers;
        for (uint32_t passIdx = 0; passIdx < m_Passes.size(); ++passIdx)
        {
            if (m_Passes[passIdx].culled)
                continue;

            for (uint32_t bufIdx = 0; bufIdx < m_Buffers.size(); ++bufIdx)
            {
                auto &buf = m_Buffers[bufIdx];
                if (buf.imported || buf.firstPass != passIdx)
                    continue;

                ++m_Stats.transientBuffers;
                if (pool)
                {
                    bool reused = false;
                    buf.buffer = pool->AcquireTransientBuffer(buf.desc, buf.name, reused, headless);
                    if (reused)
                        ++m_Stats.aliasedTransientReuses;
                }
                else if (!headless && buf.desc.size > 0)
                {
                    DeviceManager *dm = DeviceManager::GetInstance();
                    if (dm && dm->GetDevice())
                    {
                        nri::BufferDesc nriDesc = {};
                        nriDesc.size = buf.desc.size;
                        nriDesc.usage = buf.desc.usage;
                        nriDesc.structureStride = buf.desc.structureStride;
                        nri::Buffer *created = nullptr;
                        if (dm->GetCoreInterface().CreateCommittedBuffer(*dm->GetDevice(), nri::MemoryLocation::DEVICE, 1.0f, nriDesc, created) == nri::Result::SUCCESS && created)
                        {
                            buf.buffer = created;
                            m_OwnedUnpooledBuffers.push_back(created);
                        }
                    }
                }
                activeTransientBuffers.push_back(bufIdx);
            }

            if (pool)
            {
                for (auto it = activeTransientBuffers.begin(); it != activeTransientBuffers.end();)
                {
                    uint32_t bufIdx = *it;
                    if (m_Buffers[bufIdx].lastPass <= passIdx)
                    {
                        pool->ReleaseBufferForAliasing(m_Buffers[bufIdx].desc, m_Buffers[bufIdx].buffer);
                        it = activeTransientBuffers.erase(it);
                    }
                    else
                    {
                        ++it;
                    }
                }
            }
        }

        if (pool)
        {
            pool->EndGraphCompilation();
        }

        // Compute 4-phase single-fork / single-join async compute schedule
        for (auto &pass : m_Passes)
        {
            pass.phase = RGExecutionPhase::PreAsyncGraphics;
        }
        m_Stats.asyncComputeWaves = 0u;

        if (m_Stats.asyncComputePasses > 0u)
        {
            const uint32_t n = static_cast<uint32_t>(m_Passes.size());
            std::vector<std::vector<uint32_t>> consumers(n);
            for (uint32_t p = 0u; p < n; ++p)
            {
                if (m_Passes[p].culled) continue;
                for (uint32_t prod : m_Passes[p].producers)
                {
                    if (prod < n && !m_Passes[prod].culled)
                        consumers[prod].push_back(p);
                }
            }

            // First mark transitive dependents of async passes (forward order since topologically sorted)
            std::vector<bool> dependsOnAsync(n, false);
            std::vector<bool> hasNonAsyncAfterAsyncProd(n, false);
            uint32_t firstAsyncOrigIdx = std::numeric_limits<uint32_t>::max();
            for (uint32_t p = 0u; p < n; ++p)
            {
                if (m_Passes[p].culled) continue;
                for (uint32_t prod : m_Passes[p].producers)
                {
                    if (prod >= n || m_Passes[prod].culled) continue;
                    if (m_Passes[prod].useAsyncCompute || dependsOnAsync[prod])
                        dependsOnAsync[p] = true;
                    if (!m_Passes[prod].useAsyncCompute && dependsOnAsync[prod])
                        hasNonAsyncAfterAsyncProd[p] = true;
                }
                // Keep a single async wave: demote an async pass if it waits on a non-async pass downstream of async.
                if (m_Passes[p].useAsyncCompute && hasNonAsyncAfterAsyncProd[p])
                {
                    m_Passes[p].useAsyncCompute = false;
                }
                if (m_Passes[p].useAsyncCompute && m_Passes[p].originalIndex < firstAsyncOrigIdx)
                {
                    firstAsyncOrigIdx = m_Passes[p].originalIndex;
                }
            }

            // Mark transitive producers of async passes (backward order)
            std::vector<bool> feedsAsync(n, false);
            for (uint32_t idx = n; idx > 0u; --idx)
            {
                const uint32_t p = idx - 1u;
                if (m_Passes[p].culled) continue;
                if (m_Passes[p].useAsyncCompute || feedsAsync[p])
                {
                    for (uint32_t prod : m_Passes[p].producers)
                    {
                        if (prod < n && !m_Passes[prod].culled)
                            feedsAsync[prod] = true;
                    }
                }
            }

            // Initial phase assignment
            uint32_t asyncCount = 0u;
            for (uint32_t p = 0u; p < n; ++p)
            {
                if (m_Passes[p].culled) continue;
                if (m_Passes[p].useAsyncCompute)
                {
                    m_Passes[p].phase = RGExecutionPhase::AsyncCompute;
                    ++asyncCount;
                }
                else if (dependsOnAsync[p])
                {
                    m_Passes[p].phase = RGExecutionPhase::PostAsyncGraphics;
                }
                else if (feedsAsync[p])
                {
                    m_Passes[p].phase = RGExecutionPhase::PreAsyncGraphics;
                }
                else if (m_Passes[p].hasSideEffects && m_Passes[p].originalIndex < firstAsyncOrigIdx)
                {
                    m_Passes[p].phase = RGExecutionPhase::PreAsyncGraphics;
                }
                else
                {
                    m_Passes[p].phase = RGExecutionPhase::OverlappedGraphics;
                }
            }

            // Detect WAR/WAW conflicts between AsyncCompute and OverlappedGraphics
            std::unordered_set<uint32_t> asyncReadTex, asyncWriteTex;
            std::unordered_set<uint32_t> asyncReadBuf, asyncWriteBuf;
            for (uint32_t p = 0u; p < n; ++p)
            {
                if (m_Passes[p].culled || m_Passes[p].phase != RGExecutionPhase::AsyncCompute) continue;
                for (const auto &acc : m_Passes[p].textureAccesses)
                {
                    if (!acc.handle.IsValid()) continue;
                    if (acc.isWrite) asyncWriteTex.insert(acc.handle.index);
                    else asyncReadTex.insert(acc.handle.index);
                }
                for (const auto &acc : m_Passes[p].bufferAccesses)
                {
                    if (!acc.handle.IsValid()) continue;
                    if (acc.isWrite) asyncWriteBuf.insert(acc.handle.index);
                    else asyncReadBuf.insert(acc.handle.index);
                }
            }

            std::queue<uint32_t> demoteQ;
            for (uint32_t p = 0u; p < n; ++p)
            {
                if (m_Passes[p].culled || m_Passes[p].phase != RGExecutionPhase::OverlappedGraphics) continue;
                bool conflict = false;
                for (const auto &acc : m_Passes[p].textureAccesses)
                {
                    if (!acc.handle.IsValid()) continue;
                    if (asyncWriteTex.contains(acc.handle.index) || (acc.isWrite && asyncReadTex.contains(acc.handle.index)))
                    {
                        conflict = true;
                        break;
                    }
                }
                if (!conflict)
                {
                    for (const auto &acc : m_Passes[p].bufferAccesses)
                    {
                        if (!acc.handle.IsValid()) continue;
                        if (asyncWriteBuf.contains(acc.handle.index) || (acc.isWrite && asyncReadBuf.contains(acc.handle.index)))
                        {
                            conflict = true;
                            break;
                        }
                    }
                }
                if (conflict)
                {
                    m_Passes[p].phase = RGExecutionPhase::PostAsyncGraphics;
                    demoteQ.push(p);
                }
            }
            while (!demoteQ.empty())
            {
                const uint32_t cur = demoteQ.front();
                demoteQ.pop();
                for (uint32_t cons : consumers[cur])
                {
                    if (!m_Passes[cons].culled && m_Passes[cons].phase == RGExecutionPhase::OverlappedGraphics)
                    {
                        m_Passes[cons].phase = RGExecutionPhase::PostAsyncGraphics;
                        demoteQ.push(cons);
                    }
                }
            }

            m_Stats.asyncComputePasses = asyncCount;
            m_Stats.asyncComputeWaves = asyncCount > 0u ? 1u : 0u;
        }
    }

    void RenderGraph::ExecuteWithAsyncCompute(
        nri::CommandBuffer *preGraphicsCmd,
        nri::CommandBuffer *computeCmd,
        nri::CommandBuffer *overlapGraphicsCmd,
        nri::CommandBuffer *postGraphicsCmd,
        const std::function<void()> &submitPreAndFork,
        const std::function<void()> &submitCompute,
        const std::function<void()> &submitOverlap,
        GPUTimer *gpuTimer)
    {
        IGN_PROFILE_FUNCTION();

        if (!m_Compiled)
            Compile(nullptr);

        DeviceManager *dm = DeviceManager::GetInstance();
        const bool hasNri = (dm != nullptr && dm->GetDevice() != nullptr);
        RGPassResources resources(*this);
        std::vector<nri::TextureBarrierDesc> texBarriers;
        std::vector<nri::BufferBarrierDesc> bufBarriers;
        texBarriers.reserve(16);
        bufBarriers.reserve(8);

        auto maskComputeStages = [](nri::StageBits s) -> nri::StageBits
        {
            return (s == nri::StageBits::NONE) ? nri::StageBits::NONE : nri::StageBits::COMPUTE_SHADER;
        };

        auto emitPass = [&](const PassNode &pass, nri::CommandBuffer *cmd, bool computeOnly, GPUTimer *timer)
        {
            const bool hasCmdAndNri = (cmd != nullptr && hasNri);
            texBarriers.clear();
            bufBarriers.clear();

            for (const auto &acc : pass.textureAccesses)
            {
                if (!acc.manageBarrier || !acc.handle.IsValid() || acc.handle.index >= m_Textures.size())
                    continue;
                const Ref<Texture> &tex = m_Textures[acc.handle.index].texture;
                if (!tex) continue;

                const nri::Layout curLayout = tex->GetCurrentLayout();
                const nri::AccessBits curAccess = tex->GetCurrentAccess();
                const nri::StageBits curStages = tex->GetCurrentStages();
                const nri::StageBits dstStages = computeOnly ? maskComputeStages(acc.stages) : acc.stages;

                const bool layoutDiffers = curLayout != acc.layout;
                const bool accessInsufficient = (curAccess | acc.access) != curAccess;
                const bool hazardWrite = acc.isWrite || IsWriteAccess(curAccess);

                if (layoutDiffers || accessInsufficient || hazardWrite)
                {
                    ++m_Stats.barriersEmitted;
                    if (hasCmdAndNri && tex->GetHandle())
                    {
                        nri::TextureBarrierDesc b{};
                        b.texture = tex->GetHandle();
                        if (curLayout == nri::Layout::UNDEFINED)
                        {
                            b.before = { nri::AccessBits::NONE, nri::Layout::UNDEFINED, nri::StageBits::NONE };
                        }
                        else
                        {
                            nri::StageBits srcStages = computeOnly ? maskComputeStages(curStages) : curStages;
                            if (!computeOnly && curLayout == nri::Layout::PRESENT && srcStages == nri::StageBits::NONE)
                                srcStages = nri::StageBits::COLOR_ATTACHMENT;
                            b.before = { curAccess, curLayout, srcStages };
                        }
                        b.after = { acc.access, acc.layout, dstStages };
                        b.mipOffset = 0;
                        b.mipNum = nri::REMAINING;
                        b.layerOffset = 0;
                        b.layerNum = nri::REMAINING;
                        b.planes = GetTexturePlanes(tex->GetFormat());
                        texBarriers.push_back(b);
                    }
                    tex->SetCurrentState(acc.layout, acc.access, dstStages);
                }
            }

            for (const auto &acc : pass.bufferAccesses)
            {
                if (!acc.handle.IsValid() || acc.handle.index >= m_Buffers.size())
                    continue;
                auto &bufNode = m_Buffers[acc.handle.index];
                if (!bufNode.buffer) continue;

                const nri::StageBits dstStages = computeOnly ? maskComputeStages(acc.stages) : acc.stages;
                const bool accessInsufficient = (bufNode.currentAccess | acc.access) != bufNode.currentAccess;
                const bool hazardWrite = acc.isWrite || IsWriteAccess(bufNode.currentAccess);
                if (accessInsufficient || hazardWrite)
                {
                    ++m_Stats.barriersEmitted;
                    if (hasCmdAndNri)
                    {
                        nri::BufferBarrierDesc b{};
                        b.buffer = bufNode.buffer;
                        b.before = { bufNode.currentAccess, computeOnly ? maskComputeStages(bufNode.currentStages) : bufNode.currentStages };
                        b.after = { acc.access, dstStages };
                        bufBarriers.push_back(b);
                    }
                    bufNode.currentAccess = acc.access;
                    bufNode.currentStages = dstStages;
                }
            }

            if (hasCmdAndNri && (!texBarriers.empty() || !bufBarriers.empty()))
            {
                nri::BarrierDesc bd{};
                bd.textures = texBarriers.empty() ? nullptr : texBarriers.data();
                bd.textureNum = static_cast<uint32_t>(texBarriers.size());
                bd.buffers = bufBarriers.empty() ? nullptr : bufBarriers.data();
                bd.bufferNum = static_cast<uint32_t>(bufBarriers.size());
                dm->GetCoreInterface().CmdBarrier(*cmd, bd);
            }

            if (pass.execute)
            {
                if (hasCmdAndNri && timer && pass.timerZone)
                {
                    const uint32_t zone = timer->BeginZone(cmd, pass.timerZone);
                    pass.execute(cmd, resources);
                    timer->EndZone(cmd, zone);
                }
                else
                {
                    pass.execute(cmd, resources);
                }
            }
        };

        // Phase 0: PreAsyncGraphics
        for (const auto &pass : m_Passes)
        {
            if (!pass.culled && pass.phase == RGExecutionPhase::PreAsyncGraphics)
                emitPass(pass, preGraphicsCmd, false, gpuTimer);
        }

        // Pre-transition any texture read by AsyncCompute into SHADER_RESOURCE on the Graphics Queue
        // so the compute-only queue never executes graphics-stage barriers.
        if (hasNri && preGraphicsCmd)
        {
            texBarriers.clear();
            for (const auto &pass : m_Passes)
            {
                if (pass.culled || pass.phase != RGExecutionPhase::AsyncCompute) continue;
                for (const auto &acc : pass.textureAccesses)
                {
                    if (acc.isWrite || !acc.handle.IsValid() || acc.handle.index >= m_Textures.size())
                        continue;
                    const Ref<Texture> &tex = m_Textures[acc.handle.index].texture;
                    if (!tex || !tex->GetHandle()) continue;
                    const nri::Layout curLayout = tex->GetCurrentLayout();
                    if (curLayout == nri::Layout::UNDEFINED) continue;
                    if (curLayout != nri::Layout::SHADER_RESOURCE || (tex->GetCurrentStages() & nri::StageBits::COMPUTE_SHADER) == 0)
                    {
                        nri::TextureBarrierDesc b{};
                        b.texture = tex->GetHandle();
                        b.before = { tex->GetCurrentAccess(), curLayout, tex->GetCurrentStages() };
                        b.after = { nri::AccessBits::SHADER_RESOURCE, nri::Layout::SHADER_RESOURCE,
                            nri::StageBits::COMPUTE_SHADER | nri::StageBits::FRAGMENT_SHADER };
                        b.mipNum = nri::REMAINING;
                        b.layerNum = nri::REMAINING;
                        b.planes = GetTexturePlanes(tex->GetFormat());
                        texBarriers.push_back(b);
                        tex->SetCurrentState(b.after.layout, b.after.access, b.after.stages);
                        ++m_Stats.barriersEmitted;
                    }
                }
            }
            if (!texBarriers.empty())
            {
                nri::BarrierDesc bd{};
                bd.textures = texBarriers.data();
                bd.textureNum = static_cast<uint32_t>(texBarriers.size());
                dm->GetCoreInterface().CmdBarrier(*preGraphicsCmd, bd);
            }
        }

        if (submitPreAndFork)
            submitPreAndFork();

        // Phase 1: AsyncCompute (no gpuTimer on compute queue to avoid cross-queue query pool races)
        for (const auto &pass : m_Passes)
        {
            if (!pass.culled && pass.phase == RGExecutionPhase::AsyncCompute)
                emitPass(pass, computeCmd, true, nullptr);
        }
        if (submitCompute)
            submitCompute();

        // Phase 2: OverlappedGraphics
        for (const auto &pass : m_Passes)
        {
            if (!pass.culled && pass.phase == RGExecutionPhase::OverlappedGraphics)
                emitPass(pass, overlapGraphicsCmd, false, gpuTimer);
        }
        if (submitOverlap)
            submitOverlap();

        // Phase 3: PostAsyncGraphics
        for (const auto &pass : m_Passes)
        {
            if (!pass.culled && pass.phase == RGExecutionPhase::PostAsyncGraphics)
                emitPass(pass, postGraphicsCmd, false, gpuTimer);
        }

        m_Stats.barrierCount = m_Stats.barriersEmitted;
    }

    void RenderGraph::Execute(nri::CommandBuffer *cmd, GPUTimer *gpuTimer)
    {
        IGN_PROFILE_FUNCTION();

        if (!m_Compiled)
        {
            Compile(nullptr);
        }

        DeviceManager *dm = DeviceManager::GetInstance();
        const bool hasCmdAndNri = (cmd != nullptr && dm != nullptr && dm->GetDevice() != nullptr);

        RGPassResources resources(*this);
        std::vector<nri::TextureBarrierDesc> texBarriers;
        std::vector<nri::BufferBarrierDesc> bufBarriers;
        texBarriers.reserve(16);
        bufBarriers.reserve(8);

        for (const auto &pass : m_Passes)
        {
            if (pass.culled)
                continue;

            texBarriers.clear();
            bufBarriers.clear();

            for (const auto &acc : pass.textureAccesses)
            {
                if (!acc.manageBarrier || !acc.handle.IsValid() || acc.handle.index >= m_Textures.size())
                    continue;

                const Ref<Texture> &tex = m_Textures[acc.handle.index].texture;
                if (!tex)
                    continue;

                const nri::Layout curLayout = tex->GetCurrentLayout();
                const nri::AccessBits curAccess = tex->GetCurrentAccess();
                const nri::StageBits curStages = tex->GetCurrentStages();

                const bool layoutDiffers = curLayout != acc.layout;
                const bool accessInsufficient = (curAccess | acc.access) != curAccess;
                const bool hazardWrite = acc.isWrite || IsWriteAccess(curAccess);

                if (layoutDiffers || accessInsufficient || hazardWrite)
                {
                    ++m_Stats.barriersEmitted;

                    if (hasCmdAndNri && tex->GetHandle())
                    {
                        nri::TextureBarrierDesc b = {};
                        b.texture = tex->GetHandle();
                        if (curLayout == nri::Layout::UNDEFINED)
                        {
                            b.before = { nri::AccessBits::NONE, nri::Layout::UNDEFINED, nri::StageBits::NONE };
                        }
                        else
                        {
                            b.before = { curAccess, curLayout, curStages };
                            if (b.before.layout == nri::Layout::PRESENT && b.before.stages == nri::StageBits::NONE)
                                b.before.stages = nri::StageBits::COLOR_ATTACHMENT;
                        }
                        b.after = { acc.access, acc.layout, acc.stages };
                        b.mipOffset = 0;
                        b.mipNum = nri::REMAINING;
                        b.layerOffset = 0;
                        b.layerNum = nri::REMAINING;
                        b.planes = GetTexturePlanes(tex->GetFormat());
                        texBarriers.push_back(b);
                    }

                    tex->SetCurrentState(acc.layout, acc.access, acc.stages);
                }
            }

            for (const auto &acc : pass.bufferAccesses)
            {
                if (!acc.handle.IsValid() || acc.handle.index >= m_Buffers.size())
                    continue;

                auto &bufNode = m_Buffers[acc.handle.index];
                if (!bufNode.buffer)
                    continue;

                const bool accessInsufficient = (bufNode.currentAccess | acc.access) != bufNode.currentAccess;
                const bool hazardWrite = acc.isWrite || IsWriteAccess(bufNode.currentAccess);
                if (accessInsufficient || hazardWrite)
                {
                    ++m_Stats.barriersEmitted;
                    if (hasCmdAndNri)
                    {
                        nri::BufferBarrierDesc b = {};
                        b.buffer = bufNode.buffer;
                        b.before = { bufNode.currentAccess, bufNode.currentStages };
                        b.after = { acc.access, acc.stages };
                        bufBarriers.push_back(b);
                    }
                    bufNode.currentAccess = acc.access;
                    bufNode.currentStages = acc.stages;
                }
            }

            if (hasCmdAndNri && (!texBarriers.empty() || !bufBarriers.empty()))
            {
                nri::BarrierDesc bd = {};
                bd.textures = texBarriers.empty() ? nullptr : texBarriers.data();
                bd.textureNum = static_cast<uint32_t>(texBarriers.size());
                bd.buffers = bufBarriers.empty() ? nullptr : bufBarriers.data();
                bd.bufferNum = static_cast<uint32_t>(bufBarriers.size());
                dm->GetCoreInterface().CmdBarrier(*cmd, bd);
            }

            if (pass.execute)
            {
                if (hasCmdAndNri && gpuTimer && pass.timerZone)
                {
                    const uint32_t zone = gpuTimer->BeginZone(cmd, pass.timerZone);
                    pass.execute(cmd, resources);
                    gpuTimer->EndZone(cmd, zone);
                }
                else
                {
                    pass.execute(cmd, resources);
                }
            }
        }
        m_Stats.barrierCount = m_Stats.barriersEmitted;
    }

    bool RenderGraph::IsPassCulled(uint32_t passIndex) const
    {
        for (const auto &pass : m_Passes)
        {
            if (pass.originalIndex == passIndex)
                return pass.culled;
        }
        return true;
    }

    RGExecutionPhase RenderGraph::GetPassPhase(uint32_t passIndex) const
    {
        for (const auto &pass : m_Passes)
        {
            if (pass.originalIndex == passIndex)
                return pass.phase;
        }
        return RGExecutionPhase::PreAsyncGraphics;
    }

    Ref<Texture> RenderGraph::GetTexture(RGTextureHandle handle) const
    {
        if (!handle.IsValid() || handle.index >= m_Textures.size())
            return nullptr;
        return m_Textures[handle.index].texture;
    }

    nri::Buffer *RenderGraph::GetBuffer(RGBufferHandle handle) const
    {
        if (!handle.IsValid() || handle.index >= m_Buffers.size())
            return nullptr;
        return m_Buffers[handle.index].buffer;
    }
}
