// Copyright (c) 2026 Evangelion Manuhutu
#pragma once
#ifndef IGN_TERRAIN_RENDERER_HPP
#define IGN_TERRAIN_RENDERER_HPP

#include "ignite/core/base.hpp"
#include "ignite/core/device/device_manager.hpp"
#include "ignite/terrain/terrain.hpp"

namespace ignite
{
    class TerrainComponent;

    class IGN_API TerrainRenderer
    {
    public:
        TerrainRenderer() = default;
        ~TerrainRenderer() = default;

        void Init();
        void RebuildMesh(nri::CommandBuffer *cmd, TerrainComponent &comp, const glm::mat4 &worldTransform);
        void SyncGPU(nri::CommandBuffer *cmd, TerrainComponent &comp, const glm::mat4 &worldTransform);
        void UpdateDirtyChunks(nri::CommandBuffer *cmd, TerrainComponent &comp);
        void EnsureGPUTextures(TerrainComponent &comp);
        void UploadGPUTextures(TerrainComponent &comp, bool uploadHeight, bool uploadSplat, bool uploadFoliage);

        static void BuildChunkLODIndices(
            uint32_t chunkResX,
            uint32_t chunkResZ,
            uint32_t lodLevel,
            std::vector<uint32_t> &outIndices);

        static uint32_t SelectChunkLOD(
            const TerrainChunk &chunk,
            const glm::mat4 &worldTransform,
            const glm::vec3 &cameraPos,
            float viewportHeight,
            float fovYRadians,
            float maxPixelError,
            float lodBias,
            uint32_t maxLodLevels,
            uint32_t prevLod);
    };
}

#endif
