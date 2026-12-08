// Copyright (c) 2026 Evangelion Manuhutu

#pragma once
#ifndef IGN_MESH_OPTIMIZER_HPP
#define IGN_MESH_OPTIMIZER_HPP

#include "ignite/core/base.hpp"
#include "ignite/graphics/vertex_data.hpp"
#include "ignite/math/aabb.hpp"

#include <cstdint>
#include <vector>

namespace nri
{
    struct CommandBuffer;
}

namespace ignite
{
    class IndexBuffer;
    template<MeshVertex VertexType_T>
    struct MeshPrimitive;

    struct IGN_API MeshLODGenConfig
    {
        float targetRatio = 0.5f;
        float screenSizeThreshold = 0.35f;
        float maxError = 0.01f;
        bool allowSloppyFallback = false;
    };

    struct IGN_API MeshLODSettings
    {
        bool autoGenerateLODs = true;
        bool optimizeOnImport = true;
        uint32_t lodCount = 4;
        float lodBias = 0.0f;
        int32_t forcedLOD = -1;
        std::vector<MeshLODGenConfig> levels;

        static MeshLODSettings Default();
    };

    struct IGN_API MeshOptimizerStats
    {
        uint32_t verticesBefore = 0;
        uint32_t verticesAfter = 0;
        uint32_t trianglesBefore = 0;
        uint32_t trianglesAfter = 0;
        float acmrBefore = 0.0f;
        float acmrAfter = 0.0f;
        float atvrBefore = 0.0f;
        float atvrAfter = 0.0f;
    };

    struct IGN_API MeshLODLevel
    {
        std::vector<uint32_t> indices;
        Ref<IndexBuffer> indexBuffer;
        float screenSizeThreshold = 0.0f;
        float targetRatio = 1.0f;
        float maxError = 0.01f;
        float achievedError = 0.0f;
        bool allowSloppyFallback = false;

        uint32_t GetTriangleCount() const
        {
            return static_cast<uint32_t>(indices.size() / 3u);
        }

        void WriteBuffer(nri::CommandBuffer *cmd = nullptr);
    };

    class IGN_API MeshOptimizer
    {
    public:
        static bool OptimizePrimitive(MeshPrimitive<VertexMeshStatic> &primitive, MeshOptimizerStats *outStats = nullptr);
        static bool OptimizePrimitive(MeshPrimitive<VertexMeshAnim> &primitive, MeshOptimizerStats *outStats = nullptr);

        static void GenerateLODs(MeshPrimitive<VertexMeshStatic> &primitive, const MeshLODSettings &settings);
        static void GenerateLODs(MeshPrimitive<VertexMeshAnim> &primitive, const MeshLODSettings &settings);

        static float ComputeProjectedScreenSize(const AABB &worldAABB, const glm::vec3 &cameraPos, float projScaleY);

        static uint32_t SelectLOD(
            const MeshLODSettings &settings,
            uint32_t availableLodCount,
            const std::vector<float> &thresholds,
            float projectedScreenSize,
            float globalLodBias = 0.0f,
            int32_t componentForcedLOD = -1,
            float componentLodBias = 0.0f,
            int32_t previousLOD = -1,
            float hysteresis = 0.08f);
    };
}

#endif
