// Copyright (c) 2026 Evangelion Manuhutu

#pragma once
#ifndef IGN_GLOBAL_SDF_CLIPMAP_HPP
#define IGN_GLOBAL_SDF_CLIPMAP_HPP

#include "ignite/core/base.hpp"
#include "ignite/core/types.hpp"
#include "ignite/graphics/binding_set.hpp"
#include "ignite/graphics/buffers/constant_buffer.hpp"
#include "ignite/graphics/gi/scgi_types.hpp"
#include "ignite/math/aabb.hpp"

#include <NRI.h>
#include <glm/glm.hpp>
#include <array>
#include <cstdint>
#include <vector>

namespace ignite
{
    class Texture;
    class Shader;
    class GPUSceneBuffer;

    struct VoxelBox
    {
        glm::ivec3 minVoxel{ 0 };
        glm::ivec3 sizeVoxel{ 0 };
    };

    struct alignas(16) GlobalSDFParamsGPU
    {
        glm::vec4 cascadeOriginAndVoxelSize[kSCGIMaxCascades]{};
        glm::vec4 cascadeExtentAndMaxDist[kSCGIMaxCascades]{};
        glm::ivec4 cascadeTexIndices{ -1, -1, -1, -1 };
        glm::vec4 spatialGridOriginAndExtent{ 0.0f };
        glm::vec4 spatialCellSizeAndActiveCascades{ 1.0f, 1.0f, 1.0f, 3.0f };
    };
    static_assert(sizeof(GlobalSDFParamsGPU) == 176, "GlobalSDFParamsGPU must match HLSL layout (176 bytes)");

    // Up to 4-cascade toroidal Global SDF 3D clipmap (128^3 R8_SNORM / R16_SFLOAT fallback).
    // Supports incremental toroidal scrolling, movable dirty-AABB updates, and Terrain heightfield SDF.
    class IGN_API GlobalSDFClipmap
    {
    public:
        static constexpr uint32_t kMaxDirtyBoxesPerCascadePerFrame = 8u;
        static constexpr std::array<float, kSCGIMaxCascades> kCascadeExtents = { 16.0f, 48.0f, 144.0f, 384.0f };

        GlobalSDFClipmap(uint32_t activeCascadeCount = kSCGICascadeCount);
        ~GlobalSDFClipmap();

        GlobalSDFClipmap(const GlobalSDFClipmap &) = delete;
        GlobalSDFClipmap &operator=(const GlobalSDFClipmap &) = delete;

        void Shutdown();
        void Reset();

        void SetActiveCascadeCount(uint32_t count);
        uint32_t GetActiveCascadeCount() const { return m_ActiveCascadeCount; }
        float GetCascadeExtent(uint32_t idx) const;

        // Pure CPU toroidal scroll delta helper (unit-testable).
        // Returns up to 3 non-overlapping axis-aligned slab boxes covering only newly exposed
        // world voxels when origin shifts from prevOriginVoxel to currOriginVoxel.
        static void ComputeScrollDirtyRegions(
            const glm::ivec3 &prevOriginVoxel,
            const glm::ivec3 &currOriginVoxel,
            int32_t dim,
            std::vector<VoxelBox> &outBoxes);

        void Update(
            nri::CommandBuffer *cmd,
            const GPUSceneBuffer &gpuScene,
            const glm::vec3 &cameraPos,
            uint32_t frameSlot);

        const GlobalSDFParamsGPU &GetParamsGPU() const { return m_ParamsGPU; }
        Ref<Texture> GetCascadeTexture(uint32_t idx) const { return idx < m_ActiveCascadeCount ? m_Cascades[idx] : nullptr; }
        bool IsInitialized() const { return m_Initialized && m_Cascades[0] != nullptr; }

    private:
        struct alignas(16) UpdateCB
        {
            GlobalSDFParamsGPU sdf{};
            GPUTerrainSDFDesc terrain{};
            glm::ivec3 boxMinVoxel{ 0 };
            uint32_t cascadeIndex = 0u;
            glm::uvec3 boxSizeVoxel{ 0 };
            uint32_t _pad = 0u;
        };

        void CreateTextures();
        void EnsureCascadeTexture(uint32_t idx);
        void EnsurePipeline();
        void UpdateParams(const GPUSceneBuffer &gpuScene);

        uint32_t m_ActiveCascadeCount = kSCGICascadeCount;
        std::array<Ref<Texture>, kSCGIMaxCascades> m_Cascades{};
        std::array<glm::ivec3, kSCGIMaxCascades> m_OriginVoxels{};
        std::array<bool, kSCGIMaxCascades> m_CascadeValid{ false, false, false, false };

        GlobalSDFParamsGPU m_ParamsGPU{};
        bool m_Initialized = false;

        BindingLayoutDesc m_UpdateLayout;
        nri::PipelineLayout *m_UpdatePipelineLayout = nullptr;
        nri::Pipeline *m_UpdatePipeline = nullptr;
        Ref<Shader> m_UpdateShader;
        nri::Descriptor *m_LinearClampSampler = nullptr;

        std::array<Ref<ConstantBuffer>, kSCGIMaxCascades * (kMaxDirtyBoxesPerCascadePerFrame + 4u)> m_UpdateCBs{};
    };
}

#endif
