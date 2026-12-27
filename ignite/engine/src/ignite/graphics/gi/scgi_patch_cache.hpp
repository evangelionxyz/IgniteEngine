// Copyright (c) 2026 Evangelion Manuhutu

#pragma once
#ifndef IGN_SCGI_PATCH_CACHE_HPP
#define IGN_SCGI_PATCH_CACHE_HPP

#include "ignite/core/base.hpp"
#include "ignite/graphics/binding_set.hpp"
#include "ignite/graphics/buffers/constant_buffer.hpp"
#include "ignite/graphics/gi/scgi_types.hpp"

#include <NRI.h>
#include <glm/glm.hpp>
#include <array>
#include <cstdint>

namespace ignite
{
    class Texture;
    class Shader;
    class ICamera;

    // Persistent 5D World-Space Spatial Hash Grid & Patch Cache (Phase 1).
    class IGN_API SCGIPatchCache
    {
    public:
        SCGIPatchCache() = default;
        ~SCGIPatchCache();

        SCGIPatchCache(const SCGIPatchCache &) = delete;
        SCGIPatchCache &operator=(const SCGIPatchCache &) = delete;

        void Initialize();
        void Shutdown();
        void RequestClear() { m_NeedsClear = true; m_NeedsSHClear = false; m_DefragCursor = 0u; }
        void RequestClearSH() { m_NeedsSHClear = true; }

        void ClearIfNeeded(nri::CommandBuffer *cmd);

        void DispatchAlloc(
            nri::CommandBuffer *cmd,
            const Ref<Texture> &depthTex,
            const Ref<Texture> &normalTex,
            ICamera *camera,
            const glm::mat4 &projection,
            uint32_t fullWidth,
            uint32_t fullHeight,
            uint32_t frameIndex,
            float baseHalfExtent,
            float baseCellSize,
            uint32_t activeCascades);

        void DispatchDefrag(
            nri::CommandBuffer *cmd,
            const glm::vec3 &cameraPos,
            uint32_t frameIndex,
            float baseHalfExtent,
            uint32_t activeCascades,
            uint32_t defragBudget = 16384u,
            uint32_t evictionFrames = 20u);

        void SwapSHPingPong() { m_CurrSHIndex ^= 1u; }
        uint32_t GetCurrSHIndex() const { return m_CurrSHIndex; }
        uint32_t GetPrevSHIndex() const { return m_CurrSHIndex ^ 1u; }

        nri::Buffer *GetHashTableBuffer() const { return m_HashTable.buf; }
        nri::Descriptor *GetHashTableSRV() const { return m_HashTable.srv; }
        nri::Descriptor *GetHashTableUAV() const { return m_HashTable.uav; }

        nri::Buffer *GetPatchMetaBuffer() const { return m_PatchMeta.buf; }
        nri::Descriptor *GetPatchMetaSRV() const { return m_PatchMeta.srv; }
        nri::Descriptor *GetPatchMetaUAV() const { return m_PatchMeta.uav; }

        nri::Buffer *GetActiveStampBuffer() const { return m_ActiveStamp.buf; }
        nri::Descriptor *GetActiveStampUAV() const { return m_ActiveStamp.uav; }

        nri::Buffer *GetFreeStackBuffer() const { return m_FreeStack.buf; }
        nri::Descriptor *GetFreeStackUAV() const { return m_FreeStack.uav; }
        nri::Buffer *GetFreeCounterBuffer() const { return m_FreeCounter.buf; }
        nri::Descriptor *GetFreeCounterUAV() const { return m_FreeCounter.uav; }

        nri::Buffer *GetActiveListBuffer() const { return m_ActiveList.buf; }
        nri::Descriptor *GetActiveListSRV() const { return m_ActiveList.srv; }
        nri::Descriptor *GetActiveListUAV() const { return m_ActiveList.uav; }
        nri::Buffer *GetActiveCountBuffer() const { return m_ActiveCount.buf; }
        nri::Descriptor *GetActiveCountSRV() const { return m_ActiveCount.srv; }
        nri::Descriptor *GetActiveCountUAV() const { return m_ActiveCount.uav; }

        nri::Buffer *GetPatchSHRawBuffer() const { return m_PatchSHRaw.buf; }
        nri::Descriptor *GetPatchSHRawSRV() const { return m_PatchSHRaw.srv; }
        nri::Descriptor *GetPatchSHRawUAV() const { return m_PatchSHRaw.uav; }

        nri::Buffer *GetPatchSHBuffer(uint32_t idx) const { return m_PatchSH[idx & 1u].buf; }
        nri::Descriptor *GetPatchSHSRV(uint32_t idx) const { return m_PatchSH[idx & 1u].srv; }
        nri::Descriptor *GetPatchSHUAV(uint32_t idx) const { return m_PatchSH[idx & 1u].uav; }

        bool IsInitialized() const { return m_Initialized; }

    private:
        struct GPUBuffer
        {
            nri::Buffer *buf = nullptr;
            nri::Descriptor *srv = nullptr;
            nri::Descriptor *uav = nullptr;
        };

        struct alignas(16) ClearCB
        {
            glm::uvec4 counts{ kSCGIHashCapacity, kSCGIMaxPatches, 0u, 0u };
        };

        struct alignas(16) AllocCB
        {
            glm::mat4 projInv{ 1.0f };
            glm::mat4 viewInv{ 1.0f };
            glm::vec4 camPosAndHalfExtent{ 0.0f };           // xyz = camPos, w = baseHalfExtent
            glm::vec4 cellParams{ 0.25f, 0.0f, 0.0f, 0.0f }; // x = baseCellSize
            glm::uvec4 resAndQuarter{ 1u };                  // xy = fullW/fullH, zw = hW/hH
            glm::uvec4 frameAndCascades{ 4u, 0u, 0u, 0u };   // x = activeCascades, y = frameIndex
        };

        struct alignas(16) DefragCB
        {
            glm::vec4 camPosAndHalfExtent{ 0.0f }; // xyz = camPos, w = baseHalfExtent
            glm::uvec4 params{ 0u };               // x = startSlot, y = budget, z = frameIndex, w = evictionFrames
            glm::uvec4 extra{ kSCGINumCascades, kSCGIHashCapacity, 0u, 0u };
        };

        void CreateBuffer(GPUBuffer &out, uint64_t bytes, uint32_t stride, const char *name);
        void DestroyBuffer(GPUBuffer &b);
        void EnsurePipelines();

        static constexpr uint32_t kCBSlots = 8u; // >= ISceneRenderer::m_CommandBufferSlots (6)

        bool m_Initialized = false;
        bool m_NeedsClear = true;
        bool m_NeedsSHClear = false;
        uint32_t m_CurrSHIndex = 0u;
        uint32_t m_DefragCursor = 0u;
        uint32_t m_CBSlot = 0u;

        GPUBuffer m_HashTable;
        GPUBuffer m_PatchMeta;
        GPUBuffer m_ActiveStamp;
        GPUBuffer m_FreeStack;
        GPUBuffer m_FreeCounter;
        GPUBuffer m_ActiveList;
        GPUBuffer m_ActiveCount;
        GPUBuffer m_PatchSHRaw;
        std::array<GPUBuffer, 2> m_PatchSH{};

        BindingLayoutDesc m_ClearLayout;
        BindingLayoutDesc m_AllocLayout;
        BindingLayoutDesc m_DefragLayout;
        nri::PipelineLayout *m_ClearPL = nullptr;
        nri::PipelineLayout *m_AllocPL = nullptr;
        nri::PipelineLayout *m_DefragPL = nullptr;
        nri::Pipeline *m_ClearPipe = nullptr;
        nri::Pipeline *m_AllocPipe = nullptr;
        nri::Pipeline *m_DefragPipe = nullptr;
        Ref<Shader> m_ClearShader;
        Ref<Shader> m_AllocShader;
        Ref<Shader> m_DefragShader;
        std::array<Ref<ConstantBuffer>, kCBSlots> m_ClearCBs{};
        std::array<Ref<ConstantBuffer>, kCBSlots> m_ClearActiveOnlyCBs{};
        std::array<Ref<ConstantBuffer>, kCBSlots> m_AllocCBs{};
        std::array<Ref<ConstantBuffer>, kCBSlots> m_DefragCBs{};
    };
}

#endif
