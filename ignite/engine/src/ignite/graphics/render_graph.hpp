// Copyright (c) 2026 Evangelion Manuhutu

#pragma once
#ifndef IGN_RENDER_GRAPH_HPP
#define IGN_RENDER_GRAPH_HPP

#include "ignite/core/base.hpp"
#include "ignite/graphics/texture.hpp"
#include "ignite/graphics/render_target.hpp"
#include "ignite/graphics/gpu_timer.hpp"

#include <NRI.h>
#include <cstdint>
#include <functional>
#include <limits>
#include <string>
#include <unordered_map>
#include <vector>

namespace ignite
{
    struct IGN_API RGTextureHandle
    {
        uint32_t index = std::numeric_limits<uint32_t>::max();

        bool IsValid() const { return index != std::numeric_limits<uint32_t>::max(); }
        bool operator==(const RGTextureHandle &) const = default;
    };

    struct IGN_API RGBufferHandle
    {
        uint32_t index = std::numeric_limits<uint32_t>::max();

        bool IsValid() const { return index != std::numeric_limits<uint32_t>::max(); }
        bool operator==(const RGBufferHandle &) const = default;
    };

    struct IGN_API RGTextureDesc
    {
        uint32_t width = 1;
        uint32_t height = 1;
        uint32_t depth = 1;
        uint32_t mipLevels = 1;
        uint32_t arraySize = 1;
        uint32_t sampleCount = 1;
        nri::Format format = nri::Format::RGBA8_UNORM;
        bool isRenderTarget = true;
        bool isUAV = false;
        bool linearFiltering = true;

        bool operator==(const RGTextureDesc &) const = default;
    };

    struct IGN_API RGBufferDesc
    {
        uint64_t size = 0;
        nri::BufferUsageBits usage = nri::BufferUsageBits::SHADER_RESOURCE_STORAGE;
        uint32_t structureStride = 0;

        bool operator==(const RGBufferDesc &) const = default;
    };

    struct IGN_API RGTextureDescHash
    {
        size_t operator()(const RGTextureDesc &d) const noexcept;
    };

    struct IGN_API RGBufferDescHash
    {
        size_t operator()(const RGBufferDesc &d) const noexcept;
    };

    enum class RGPassType : uint8_t
    {
        Graphics = 0,
        Compute,
        Transfer,
        Custom
    };

    enum class RGExecutionPhase : uint8_t
    {
        PreAsyncGraphics = 0,
        AsyncCompute = 1,
        OverlappedGraphics = 2,
        PostAsyncGraphics = 3
    };

    struct IGN_API RenderGraphStats
    {
        uint32_t totalPasses = 0;
        uint32_t executedPasses = 0;
        uint32_t culledPasses = 0;
        uint32_t transientTextures = 0;
        uint32_t transientBuffers = 0;
        uint32_t pooledTransientAllocations = 0;
        uint32_t aliasedTransientReuses = 0;
        uint32_t barriersEmitted = 0;
        uint32_t barrierCount = 0;
        uint32_t asyncComputePasses = 0;
        uint32_t asyncComputeWaves = 0;
    };

    class RenderGraph;

    class IGN_API RGPassBuilder
    {
    public:
        void ReadTexture(RGTextureHandle handle, nri::StageBits stages = nri::StageBits::FRAGMENT_SHADER | nri::StageBits::COMPUTE_SHADER);
        void ReadDepthTexture(RGTextureHandle handle, nri::StageBits stages = nri::StageBits::FRAGMENT_SHADER | nri::StageBits::COMPUTE_SHADER);
        void WriteStorageTexture(RGTextureHandle handle, nri::StageBits stages = nri::StageBits::COMPUTE_SHADER);
        void WriteColor(RGTextureHandle handle);
        void WriteDepth(RGTextureHandle handle);
        void ReadDepthAttachment(RGTextureHandle handle);
        void CopySource(RGTextureHandle handle);
        void CopyDest(RGTextureHandle handle);
        void ResolveSource(RGTextureHandle handle);
        void ResolveDest(RGTextureHandle handle);

        // Marks a texture as produced by an encapsulated subsystem (Bloom, GTAO, SSR, CSM, etc.)
        // that manages its own internal barriers and calls Texture::SetCurrentState itself.
        void ProduceExternalTexture(RGTextureHandle handle);

        void ReadBuffer(RGBufferHandle handle, nri::AccessBits access, nri::StageBits stages);
        void WriteBuffer(RGBufferHandle handle, nri::AccessBits access, nri::StageBits stages);

        void HasSideEffects() { m_HasSideEffects = true; }
        void UseAsyncCompute(bool enabled = true) { m_UseAsyncCompute = enabled; }
        void SetGPUTimerZone(const char *zoneName) { m_TimerZone = zoneName; }

    private:
        friend class RenderGraph;

        struct TextureAccess
        {
            RGTextureHandle handle;
            nri::Layout layout = nri::Layout::SHADER_RESOURCE;
            nri::AccessBits access = nri::AccessBits::SHADER_RESOURCE;
            nri::StageBits stages = nri::StageBits::ALL;
            bool isWrite = false;
            bool manageBarrier = true;
        };

        struct BufferAccess
        {
            RGBufferHandle handle;
            nri::AccessBits access = nri::AccessBits::NONE;
            nri::StageBits stages = nri::StageBits::ALL;
            bool isWrite = false;
        };

        void AddTextureAccess(RGTextureHandle handle, nri::Layout layout, nri::AccessBits access, nri::StageBits stages, bool isWrite, bool manageBarrier);

        std::vector<TextureAccess> m_TextureAccesses;
        std::vector<BufferAccess> m_BufferAccesses;
        bool m_HasSideEffects = false;
        bool m_UseAsyncCompute = false;
        const char *m_TimerZone = nullptr;
    };

    class IGN_API RGPassResources
    {
    public:
        Ref<Texture> GetTexture(RGTextureHandle handle) const;
        nri::Buffer *GetBuffer(RGBufferHandle handle) const;

    private:
        friend class RenderGraph;
        explicit RGPassResources(const RenderGraph &graph) : m_Graph(graph) {}
        const RenderGraph &m_Graph;
    };

    class IGN_API RenderGraphResourcePool
    {
    public:
        RenderGraphResourcePool() = default;
        ~RenderGraphResourcePool() = default;

        // Advances frame counter and evicts pooled resources unused for > maxUnusedFrames.
        // Returns true if any GPU resources were evicted so callers can invalidate descriptor caches.
        bool BeginFrame(uint32_t maxUnusedFrames = 120);
        void Clear();

        Ref<Texture> AcquireTexture(const RGTextureDesc &desc, const std::string &debugName, bool &outReused, bool headless = false);
        void ReleaseTextureForAliasing(const RGTextureDesc &desc, const Ref<Texture> &texture);
        nri::Buffer *AcquireTransientBuffer(const RGBufferDesc &desc, const std::string &debugName, bool &outReused, bool headless = false);
        void ReleaseBufferForAliasing(const RGBufferDesc &desc, nri::Buffer *buffer);
        void EndGraphCompilation();

        Ref<RenderTarget> AcquireTransientRenderTarget(const Ref<Texture> &colorTex, const Ref<Texture> &depthTex, const std::string &debugName);

        uint32_t GetPooledTextureCount() const { return static_cast<uint32_t>(m_TexturePool.size()); }
        uint32_t GetPooledBufferCount() const { return static_cast<uint32_t>(m_BufferPool.size()); }

    private:
        struct PooledTextureEntry
        {
            RGTextureDesc desc;
            Ref<Texture> texture;
            uint64_t lastUsedFrame = 0;
            bool inUseInCurrentGraph = false;
        };

        struct PooledBufferEntry
        {
            RGBufferDesc desc;
            nri::Buffer *buffer = nullptr;
            uint64_t lastUsedFrame = 0;
            bool inUseInCurrentGraph = false;
        };

        struct TransientRTKey
        {
            const Texture *color = nullptr;
            const Texture *depth = nullptr;
            bool operator==(const TransientRTKey &) const = default;
        };

        struct TransientRTKeyHash
        {
            size_t operator()(const TransientRTKey &k) const noexcept;
        };

        struct PooledRTEntry
        {
            Ref<RenderTarget> rt;
            uint64_t lastUsedFrame = 0;
        };

        std::vector<PooledTextureEntry> m_TexturePool;
        std::vector<PooledBufferEntry> m_BufferPool;
        std::unordered_map<TransientRTKey, PooledRTEntry, TransientRTKeyHash> m_RenderTargetCache;
        uint64_t m_FrameIndex = 0;
    };

    class IGN_API RenderGraph
    {
    public:
        void Reset();

        RGTextureHandle ImportTexture(const std::string &name, const Ref<Texture> &texture);
        RGTextureHandle CreateTexture(const std::string &name, const RGTextureDesc &desc);
        RGBufferHandle ImportBuffer(const std::string &name, nri::Buffer *buffer,
            nri::AccessBits initialAccess = nri::AccessBits::NONE,
            nri::StageBits initialStages = nri::StageBits::NONE);
        RGBufferHandle CreateBuffer(const std::string &name, const RGBufferDesc &desc);

        void MarkOutput(RGTextureHandle handle);

        using PassExecuteFn = std::function<void(nri::CommandBuffer *, const RGPassResources &)>;
        uint32_t AddPass(const std::string &name, RGPassType type,
            const std::function<void(RGPassBuilder &)> &setup,
            PassExecuteFn execute);

        void Compile(RenderGraphResourcePool *pool = nullptr);
        void Execute(nri::CommandBuffer *cmd, GPUTimer *gpuTimer = nullptr);
        void ExecuteWithAsyncCompute(
            nri::CommandBuffer *preGraphicsCmd,
            nri::CommandBuffer *computeCmd,
            nri::CommandBuffer *overlapGraphicsCmd,
            nri::CommandBuffer *postGraphicsCmd,
            const std::function<void()> &submitPreAndFork,
            const std::function<void()> &submitCompute,
            const std::function<void()> &submitOverlap,
            GPUTimer *gpuTimer = nullptr);

        const RenderGraphStats &GetStats() const { return m_Stats; }
        bool IsPassCulled(uint32_t passIndex) const;
        RGExecutionPhase GetPassPhase(uint32_t passIndex) const;
        bool HasAsyncComputeWork() const { return m_Stats.asyncComputeWaves > 0u; }
        Ref<Texture> GetTexture(RGTextureHandle handle) const;
        nri::Buffer *GetBuffer(RGBufferHandle handle) const;

    private:
        struct TextureNode
        {
            std::string name;
            RGTextureDesc desc;
            Ref<Texture> texture;
            bool imported = false;
            bool isOutput = false;
            uint32_t firstPass = std::numeric_limits<uint32_t>::max();
            uint32_t lastPass = 0;
        };

        struct BufferNode
        {
            std::string name;
            RGBufferDesc desc;
            nri::Buffer *buffer = nullptr;
            bool imported = true;
            nri::AccessBits currentAccess = nri::AccessBits::NONE;
            nri::StageBits currentStages = nri::StageBits::NONE;
            uint32_t firstPass = std::numeric_limits<uint32_t>::max();
            uint32_t lastPass = 0;
        };

        struct PassNode
        {
            std::string name;
            RGPassType type = RGPassType::Graphics;
            uint32_t originalIndex = 0;
            std::vector<RGPassBuilder::TextureAccess> textureAccesses;
            std::vector<RGPassBuilder::BufferAccess> bufferAccesses;
            std::vector<uint32_t> producers;
            PassExecuteFn execute;
            const char *timerZone = nullptr;
            bool hasSideEffects = false;
            bool useAsyncCompute = false;
            bool culled = false;
            RGExecutionPhase phase = RGExecutionPhase::PreAsyncGraphics;
        };

        std::vector<TextureNode> m_Textures;
        std::vector<BufferNode> m_Buffers;
        std::vector<PassNode> m_Passes;
        std::vector<nri::Buffer *> m_OwnedUnpooledBuffers;
        RenderGraphStats m_Stats;
        bool m_Compiled = false;
    };
}

#endif
