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

    struct IGN_API alignas(16) VirtualClusterGPU
    {
        glm::vec3 boundCenter{ 0.0f };
        float boundRadius = 0.0f;

        glm::vec3 groupBoundCenter{ 0.0f };
        float groupBoundRadius = 0.0f;

        glm::vec3 coneAxis{ 0.0f };
        float coneCutoff = 1.0f;

        glm::vec3 aabbMin{ 0.0f };
        uint32_t vertexOffset = 0;

        glm::vec3 aabbMax{ 0.0f };
        uint32_t triangleOffset = 0;

        float lodError = 0.0f;
        float parentError = 3.402823466e+38f; // FLT_MAX for root clusters
        uint32_t vertexCount = 0;
        uint32_t triangleCount = 0;

        uint32_t lodLevel = 0;
        uint32_t groupId = 0;
        uint32_t materialIndex = 0;
        uint32_t _pad = 0;
    };

    struct IGN_API VirtualGeometryBuildConfig
    {
        uint32_t maxVerticesPerCluster = 64;
        uint32_t maxTrianglesPerCluster = 128;
        uint32_t targetGroupSize = 4;
        uint32_t maxLodLevels = 12;
        float coneWeight = 0.25f;
        float simplifyRatio = 0.5f;
        uint32_t materialIndex = 0;
    };

    struct IGN_API VirtualGeometryData
    {
        std::vector<VirtualClusterGPU> clusters;
        std::vector<uint32_t> clusterVertices;
        std::vector<uint8_t> clusterTriangles;
        uint32_t maxLodLevel = 0;
        uint32_t leafClusterCount = 0;

        bool IsValid() const
        {
            return !clusters.empty() && !clusterVertices.empty() && !clusterTriangles.empty();
        }
    };

    class IGN_API MeshOptimizer
    {
    public:
        static bool OptimizePrimitive(MeshPrimitive<VertexMeshStatic> &primitive, MeshOptimizerStats *outStats = nullptr);
        static bool OptimizePrimitive(MeshPrimitive<VertexMeshAnim> &primitive, MeshOptimizerStats *outStats = nullptr);

        static void GenerateLODs(MeshPrimitive<VertexMeshStatic> &primitive, const MeshLODSettings &settings);
        static void GenerateLODs(MeshPrimitive<VertexMeshAnim> &primitive, const MeshLODSettings &settings);

        static bool BuildVirtualGeometry(
            const MeshPrimitive<VertexMeshStatic> &primitive,
            VirtualGeometryData &outData,
            const VirtualGeometryBuildConfig &config = {});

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
