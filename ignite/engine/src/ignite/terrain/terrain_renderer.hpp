// Copyright (c) 2026 Evangelion Manuhutu
#pragma once
#ifndef IGN_TERRAIN_RENDERER_HPP
#define IGN_TERRAIN_RENDERER_HPP

#include "ignite/core/base.hpp"
#include "ignite/core/device/device_manager.hpp"
#include "ignite/terrain/terrain.hpp"
#include "ignite/terrain/terrain_tile_streamer.hpp"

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
        void UpdateTileStreaming(TerrainComponent &comp, const glm::vec3 &cameraLocalPos, const std::filesystem::path &terPath = {});
        void EnsureGPUTextures(TerrainComponent &comp);
        void UploadGPUTextures(TerrainComponent &comp, bool uploadHeight, bool uploadSplat, bool uploadFoliage);

        const TerrainTileStreamer &GetTileStreamer() const { return m_TileStreamer; }

        static void BuildChunkLODIndices(
            uint32_t chunkResX,
            uint32_t chunkResZ,
            uint32_t lodLevel,
            std::vector<uint32_t> &outIndices,
            uint8_t coarseNeighborMask = 0,
            const TerrainData *holeData = nullptr,
            uint32_t startX = 0,
            uint32_t startZ = 0,
            bool buildSkirts = false);

        static void RelaxChunkLODs(std::vector<uint32_t> &chunkLods, uint32_t chunkCount);
        static uint8_t ComputeCoarseNeighborMask(
            uint32_t gridX,
            uint32_t gridZ,
            uint32_t chunkCount,
            const std::vector<uint32_t> &chunkLods);

        static void GetOrBuildStitchedLODBuffer(
            nri::CommandBuffer *cmd,
            const TerrainComponent &comp,
            TerrainChunk &chunk,
            uint32_t lodLevel,
            uint8_t coarseNeighborMask,
            Ref<IndexBuffer> &outIB,
            uint32_t &outCount);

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

    private:
        TerrainTileStreamer m_TileStreamer;
        uint32_t m_ConfiguredTilesX = 0;
        uint32_t m_ConfiguredTilesZ = 0;
    };
}

#endif
