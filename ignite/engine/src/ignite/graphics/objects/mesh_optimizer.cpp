// Copyright (c) 2026 Evangelion Manuhutu

#include "ignite_pch.hpp"
#include "mesh_optimizer.hpp"
#include "mesh.hpp"
#include "ignite/graphics/buffers/index_buffer.hpp"
#include "ignite/core/buffer.hpp"

#include <meshoptimizer.h>

#include <algorithm>
#include <cmath>
#include <cstring>

namespace ignite
{
    MeshLODSettings MeshLODSettings::Default()
    {
        MeshLODSettings settings;
        settings.autoGenerateLODs = true;
        settings.optimizeOnImport = true;
        settings.lodCount = 4;
        settings.lodBias = 0.0f;
        settings.forcedLOD = -1;
        settings.levels = {
            MeshLODGenConfig{ 0.50f, 0.35f, 0.010f, false },
            MeshLODGenConfig{ 0.25f, 0.15f, 0.025f, false },
            MeshLODGenConfig{ 0.12f, 0.05f, 0.050f, false },
        };
        return settings;
    }

    void MeshLODLevel::WriteBuffer(nri::CommandBuffer *cmd)
    {
        (void)cmd;
        if (indices.empty())
            return;

        const size_t requiredBytes = sizeof(uint32_t) * indices.size();
        if (!indexBuffer || indexBuffer->GetByteSize() != requiredBytes)
        {
            indexBuffer = IndexBuffer::Create(requiredBytes);
        }

        if (indexBuffer)
        {
            indexBuffer->SetData(Buffer(indices.data(), requiredBytes));
        }
    }

    namespace
    {
        template<MeshVertex VertexT>
        bool OptimizePrimitiveImpl(MeshPrimitive<VertexT> &primitive, MeshOptimizerStats *outStats)
        {
            if (primitive.vertices.empty() || primitive.indices.empty())
                return false;

            const size_t indexCount = primitive.indices.size();
            const size_t vertexCount = primitive.vertices.size();

            MeshOptimizerStats stats;
            stats.verticesBefore = static_cast<uint32_t>(vertexCount);
            stats.trianglesBefore = static_cast<uint32_t>(indexCount / 3u);

            const meshopt_VertexCacheStatistics vcacheBefore =
                meshopt_analyzeVertexCache(primitive.indices.data(), indexCount, vertexCount, 16, 0, 0);
            const meshopt_VertexFetchStatistics vfetchBefore =
                meshopt_analyzeVertexFetch(primitive.indices.data(), indexCount, vertexCount, sizeof(VertexT));
            stats.acmrBefore = vcacheBefore.acmr;
            stats.atvrBefore = vcacheBefore.atvr;
            (void)vfetchBefore;

            std::vector<uint32_t> remap(vertexCount);
            const size_t uniqueVertices = meshopt_generateVertexRemap(
                remap.data(),
                primitive.indices.data(),
                indexCount,
                primitive.vertices.data(),
                vertexCount,
                sizeof(VertexT));

            std::vector<uint32_t> newIndices(indexCount);
            meshopt_remapIndexBuffer(newIndices.data(), primitive.indices.data(), indexCount, remap.data());

            std::vector<VertexT> newVertices(uniqueVertices);
            meshopt_remapVertexBuffer(newVertices.data(), primitive.vertices.data(), vertexCount, sizeof(VertexT), remap.data());

            meshopt_optimizeVertexCache(newIndices.data(), newIndices.data(), indexCount, uniqueVertices);

            meshopt_optimizeOverdraw(
                newIndices.data(),
                newIndices.data(),
                indexCount,
                &newVertices[0].position.x,
                uniqueVertices,
                sizeof(VertexT),
                1.05f);

            const size_t fetchedVertices = meshopt_optimizeVertexFetch(
                newVertices.data(),
                newIndices.data(),
                indexCount,
                newVertices.data(),
                uniqueVertices,
                sizeof(VertexT));
            newVertices.resize(fetchedVertices);

            const meshopt_VertexCacheStatistics vcacheAfter =
                meshopt_analyzeVertexCache(newIndices.data(), indexCount, newVertices.size(), 16, 0, 0);

            stats.verticesAfter = static_cast<uint32_t>(newVertices.size());
            stats.trianglesAfter = static_cast<uint32_t>(newIndices.size() / 3u);
            stats.acmrAfter = vcacheAfter.acmr;
            stats.atvrAfter = vcacheAfter.atvr;

            primitive.vertices = std::move(newVertices);
            primitive.indices = std::move(newIndices);

            if (outStats)
                *outStats = stats;

            return true;
        }

        template<MeshVertex VertexT>
        void GenerateLODsImpl(MeshPrimitive<VertexT> &primitive, const MeshLODSettings &settings)
        {
            primitive.lods.clear();

            if (primitive.vertices.empty() || primitive.indices.size() < 6)
                return;

            const uint32_t targetLodCount = std::clamp(settings.lodCount, 1u, 8u);
            if (targetLodCount <= 1u)
                return;

            const size_t baseIndexCount = primitive.indices.size();
            const size_t vertexCount = primitive.vertices.size();

            for (uint32_t lod = 1u; lod < targetLodCount; ++lod)
            {
                const size_t cfgIdx = static_cast<size_t>(lod - 1u);
                MeshLODGenConfig cfg;
                if (cfgIdx < settings.levels.size())
                {
                    cfg = settings.levels[cfgIdx];
                }
                else
                {
                    cfg.targetRatio = std::max(0.05f, std::pow(0.5f, static_cast<float>(lod)));
                    cfg.screenSizeThreshold = std::max(0.01f, 0.35f * std::pow(0.45f, static_cast<float>(lod - 1u)));
                    cfg.maxError = std::min(0.25f, 0.01f * std::pow(2.0f, static_cast<float>(lod - 1u)));
                    cfg.allowSloppyFallback = false;
                }

                cfg.targetRatio = std::clamp(cfg.targetRatio, 0.02f, 0.98f);
                size_t targetIndexCount = static_cast<size_t>(static_cast<double>(baseIndexCount) * static_cast<double>(cfg.targetRatio));
                targetIndexCount = (targetIndexCount / 3u) * 3u;
                targetIndexCount = std::max<size_t>(targetIndexCount, 3u);

                if (targetIndexCount >= baseIndexCount)
                {
                    targetIndexCount = (baseIndexCount > 3u) ? (baseIndexCount - 3u) : baseIndexCount;
                }

                std::vector<uint32_t> lodIndices(baseIndexCount);
                float resultError = 0.0f;

                size_t simplifiedCount = meshopt_simplify(
                    lodIndices.data(),
                    primitive.indices.data(),
                    baseIndexCount,
                    &primitive.vertices[0].position.x,
                    vertexCount,
                    sizeof(VertexT),
                    targetIndexCount,
                    cfg.maxError,
                    meshopt_SimplifyLockBorder,
                    &resultError);

                if (cfg.allowSloppyFallback &&
                    simplifiedCount > static_cast<size_t>(static_cast<double>(targetIndexCount) * 1.25))
                {
                    std::vector<uint32_t> sloppyIndices(baseIndexCount);
                    float sloppyError = 0.0f;
                    const size_t sloppyCount = meshopt_simplifySloppy(
                        sloppyIndices.data(),
                        primitive.indices.data(),
                        baseIndexCount,
                        &primitive.vertices[0].position.x,
                        vertexCount,
                        sizeof(VertexT),
                        targetIndexCount,
                        std::max(cfg.maxError * 2.0f, 0.05f),
                        &sloppyError);

                    if (sloppyCount > 0 && sloppyCount < simplifiedCount)
                    {
                        lodIndices = std::move(sloppyIndices);
                        simplifiedCount = sloppyCount;
                        resultError = sloppyError;
                    }
                }

                if (simplifiedCount < 3u)
                    break;

                lodIndices.resize(simplifiedCount);
                meshopt_optimizeVertexCache(lodIndices.data(), lodIndices.data(), lodIndices.size(), vertexCount);

                MeshLODLevel level;
                level.indices = std::move(lodIndices);
                level.screenSizeThreshold = cfg.screenSizeThreshold;
                level.targetRatio = cfg.targetRatio;
                level.maxError = cfg.maxError;
                level.achievedError = resultError;
                level.allowSloppyFallback = cfg.allowSloppyFallback;
                primitive.lods.push_back(std::move(level));
            }
        }
    }

    bool MeshOptimizer::OptimizePrimitive(MeshPrimitive<VertexMeshStatic> &primitive, MeshOptimizerStats *outStats)
    {
        return OptimizePrimitiveImpl(primitive, outStats);
    }

    bool MeshOptimizer::OptimizePrimitive(MeshPrimitive<VertexMeshAnim> &primitive, MeshOptimizerStats *outStats)
    {
        return OptimizePrimitiveImpl(primitive, outStats);
    }

    void MeshOptimizer::GenerateLODs(MeshPrimitive<VertexMeshStatic> &primitive, const MeshLODSettings &settings)
    {
        GenerateLODsImpl(primitive, settings);
    }

    void MeshOptimizer::GenerateLODs(MeshPrimitive<VertexMeshAnim> &primitive, const MeshLODSettings &settings)
    {
        GenerateLODsImpl(primitive, settings);
    }

    float MeshOptimizer::ComputeProjectedScreenSize(const AABB &worldAABB, const glm::vec3 &cameraPos, float projScaleY)
    {
        if (worldAABB.max.x < worldAABB.min.x || worldAABB.max.y < worldAABB.min.y || worldAABB.max.z < worldAABB.min.z)
            return 1.0f;

        const glm::vec3 center = worldAABB.GetCenter();
        const glm::vec3 halfExtents = worldAABB.GetSize() * 0.5f;
        const float radius = glm::length(halfExtents);
        if (radius <= 1e-5f)
            return 0.0f;

        const float dist = std::max(glm::length(center - cameraPos), 0.001f);
        const float scale = std::max(std::abs(projScaleY), 0.1f);
        return (2.0f * radius * scale) / dist;
    }

    uint32_t MeshOptimizer::SelectLOD(
        const MeshLODSettings &settings,
        uint32_t availableLodCount,
        const std::vector<float> &thresholds,
        float projectedScreenSize,
        float globalLodBias,
        int32_t componentForcedLOD,
        float componentLodBias,
        int32_t previousLOD,
        float hysteresis)
    {
        if (availableLodCount <= 1u)
            return 0u;

        const uint32_t maxLod = availableLodCount - 1u;

        if (componentForcedLOD >= 0)
            return std::min(static_cast<uint32_t>(componentForcedLOD), maxLod);

        if (settings.forcedLOD >= 0)
            return std::min(static_cast<uint32_t>(settings.forcedLOD), maxLod);

        const float totalBias = settings.lodBias + globalLodBias + componentLodBias;
        const float adjustedSize = projectedScreenSize * std::pow(2.0f, -totalBias);
        const float clampedHysteresis = std::clamp(hysteresis, 0.0f, 0.45f);
        const int32_t prevClamped = (previousLOD >= 0)
            ? std::min(previousLOD, static_cast<int32_t>(maxLod))
            : -1;

        uint32_t selected = 0u;
        for (uint32_t lod = 1u; lod <= maxLod; ++lod)
        {
            float threshold = 0.0f;
            const size_t thresholdIdx = static_cast<size_t>(lod - 1u);
            if (thresholdIdx < thresholds.size())
            {
                threshold = thresholds[thresholdIdx];
            }
            else if (thresholdIdx < settings.levels.size())
            {
                threshold = settings.levels[thresholdIdx].screenSizeThreshold;
            }
            else
            {
                threshold = std::max(0.01f, 0.35f * std::pow(0.45f, static_cast<float>(lod - 1u)));
            }

            float effectiveThreshold = threshold;
            if (prevClamped >= 0 && clampedHysteresis > 0.0f)
            {
                if (static_cast<int32_t>(lod) > prevClamped)
                    effectiveThreshold = threshold * (1.0f - clampedHysteresis);
                else
                    effectiveThreshold = threshold * (1.0f + clampedHysteresis);
            }

            if (adjustedSize < effectiveThreshold)
                selected = lod;
            else
                break;
        }

        return std::min(selected, maxLod);
    }
}
