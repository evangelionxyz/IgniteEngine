// Copyright (c) 2026 Evangelion Manuhutu

#pragma once
#ifndef IGN_SURFACE_CACHE_ATLAS_HPP
#define IGN_SURFACE_CACHE_ATLAS_HPP

#include "ignite/core/base.hpp"
#include "ignite/core/types.hpp"
#include "ignite/graphics/binding_set.hpp"
#include "ignite/graphics/buffers/constant_buffer.hpp"
#include "ignite/graphics/gi/scgi_types.hpp"
#include "ignite/graphics/gi/surface_cache_allocator.hpp"
#include "ignite/graphics/gpu_data.hpp"

#include <NRI.h>
#include <glm/glm.hpp>
#include <array>
#include <cstdint>
#include <vector>

namespace ignite
{
    class Texture;
    class RenderTarget;
    class GraphicsPipeline;
    class Shader;
    class GPUSceneBuffer;
    class ISceneRenderer;
    class Scene;

    // Manages the 7 physical Surface Cache Atlas textures (2048x2048 default), the buddy
    // quadtree page allocator (32/64/128 tiles), and the amortized raster card capture pass.
    class IGN_API SurfaceCacheAtlas
    {
    public:
        static constexpr uint32_t kDefaultAtlasSize = 2048u;
        static constexpr uint32_t kMaxCapturesPerFrame = 8u;
        static constexpr uint32_t kFramesInFlight = 3u;
        static constexpr uint64_t kTerrainCardKey = 0xFFFFFFFFFFFFFF01ull;

        SurfaceCacheAtlas(uint32_t atlasSize = kDefaultAtlasSize);
        ~SurfaceCacheAtlas();

        SurfaceCacheAtlas(const SurfaceCacheAtlas &) = delete;
        SurfaceCacheAtlas &operator=(const SurfaceCacheAtlas &) = delete;

        void Shutdown();
        void Reset();
        void Resize(uint32_t atlasSize, uint32_t maxTileSize = 128u);

        // Allocates/updates buddy pages for visible/nearby GPUCardDescs, writes packed page +
        // UV rects back into gpuScene.GetCards(), uploads cards, and rasterizes up to
        // maxCapturesPerFrame dirty tiles into the physical atlas.
        void UpdateAndCapture(
            nri::CommandBuffer *cmd,
            GPUSceneBuffer &gpuScene,
            Scene *scene,
            const glm::vec3 &cameraPos,
            uint64_t frameIndex,
            uint32_t frameSlot,
            uint32_t maxCapturesPerFrame = 6u);

        Ref<Texture> GetAlbedoAtlas() const { return m_AlbedoAtlas; }
        Ref<Texture> GetNormalAtlas() const { return m_NormalAtlas; }
        Ref<Texture> GetEmissiveAtlas() const { return m_EmissiveAtlas; }
        Ref<Texture> GetDepthAtlas() const { return m_DepthAtlas; }
        Ref<Texture> GetDirectLightAtlas() const { return m_DirectLightAtlas; }
        Ref<Texture> GetIndirectLightAtlas() const { return m_IndirectLightAtlas; }
        Ref<Texture> GetFinalRadianceAtlas() const { return m_FinalRadianceAtlas; }

        uint32_t GetAtlasSize() const { return m_AtlasSize; }
        uint32_t GetMaxTileSize() const { return m_MaxTileSize; }
        uint32_t GetAllocatedPageCount() const { return m_Allocator.GetAllocatedPageCount(); }
        uint32_t GetLastCaptureCount() const { return m_LastCaptureCount; }
        const std::vector<uint32_t> &GetLastCapturedCardIndices() const { return m_LastCapturedCardIndices; }
        bool ConsumeLightingAtlasesNeedClear()
        {
            const bool need = m_LightingAtlasesNeedClear;
            m_LightingAtlasesNeedClear = false;
            return need;
        }
        bool IsInitialized() const { return m_Initialized && m_AlbedoAtlas && m_DepthAtlas; }

        static nri::CullMode InvertCullModeForYFlip(nri::CullMode cullMode);

    private:
        struct alignas(16) TerrainCardCB
        {
            glm::vec3 cardCenter{ 0.0f };
            float extentZ = 50.0f;
            glm::vec2 cardExtentXY{ 64.0f, 64.0f };
            glm::vec2 _pad0{ 0.0f };
            glm::vec3 terrainOrigin{ 0.0f };
            float terrainWorldSize = 100.0f;
            float terrainMaxHeight = 50.0f;
            uint32_t heightmapTexIndex = 0u;
            uint32_t splat0TexIndex = 0u;
            uint32_t splat1TexIndex = 0u;
            glm::vec4 layerTint0{ 0.30f, 0.38f, 0.20f, 1.0f };
            glm::vec4 layerTint1{ 0.42f, 0.36f, 0.26f, 1.0f };
            glm::vec4 layerTint2{ 0.45f, 0.45f, 0.46f, 1.0f };
            glm::vec4 layerTint3{ 0.72f, 0.74f, 0.76f, 1.0f };
        };

        struct CaptureSlot
        {
            Ref<ConstantBuffer> cameraCB;
            Ref<ConstantBuffer> terrainCB;
            nri::Buffer *objectBuffer = nullptr;
            nri::Descriptor *objectSRV = nullptr;
            uint8_t *objectMapped = nullptr;
            uint32_t objectCapacity = 0u;
            Ref<BindingSet> set0;
            Ref<BindingSet> terrainSet0;
        };

        void CreateAtlasTextures();
        void EnsurePipelines();
        void EnsureCaptureSlots();
        void DestroyCaptureSlots();
        void BeginFullClearIfNeeded(nri::CommandBuffer *cmd);
        void EnsureSlotObjectCapacity(CaptureSlot &slot, uint32_t count);

        uint32_t m_AtlasSize = kDefaultAtlasSize;
        uint32_t m_MaxTileSize = 128u;
        SurfaceCachePageAllocator m_Allocator;
        bool m_Initialized = false;
        bool m_NeedsFullClear = true;
        bool m_LightingAtlasesNeedClear = true;
        uint32_t m_LastCaptureCount = 0u;
        std::vector<uint32_t> m_LastCapturedCardIndices;

        glm::vec3 m_LastTerrainCardCenter{ 1e9f };
        bool m_TerrainCardValid = false;

        // 7 physical Surface Cache Atlas textures
        Ref<Texture> m_AlbedoAtlas;
        Ref<Texture> m_NormalAtlas;
        Ref<Texture> m_EmissiveAtlas;
        Ref<Texture> m_DepthAtlas;
        Ref<Texture> m_DirectLightAtlas;
        Ref<Texture> m_IndirectLightAtlas;
        Ref<Texture> m_FinalRadianceAtlas;

        Ref<RenderTarget> m_CaptureRT;

        Ref<Shader> m_CardVS;
        Ref<Shader> m_CardPS;
        Ref<Shader> m_TerrainVS;
        Ref<Shader> m_TerrainPS;
        Ref<GraphicsPipeline> m_CardPSOFront;
        Ref<GraphicsPipeline> m_CardPSOBack;
        Ref<GraphicsPipeline> m_CardPSONone;
        Ref<GraphicsPipeline> m_TerrainCardPSO;

        nri::Descriptor *m_LinearClampSampler = nullptr;
        std::array<std::array<CaptureSlot, kMaxCapturesPerFrame>, kFramesInFlight> m_CaptureSlots{};
    };
}

#endif
