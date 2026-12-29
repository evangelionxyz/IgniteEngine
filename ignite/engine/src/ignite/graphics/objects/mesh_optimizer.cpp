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
#include <limits>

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
        if (indices.empty())
            return;

        const bool useDeviceLocal = (cmd != nullptr);
        const size_t requiredBytes = sizeof(uint32_t) * indices.size();
        if (!indexBuffer || indexBuffer->GetByteSize() != requiredBytes)
        {
            indexBuffer = IndexBuffer::Create(requiredBytes, "Mesh LOD Index Buffer", useDeviceLocal);
        }

        if (indexBuffer)
        {
            indexBuffer->SetData(cmd, indices.data(), requiredBytes);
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

    bool MeshOptimizer::BuildVirtualGeometry(
        const MeshPrimitive<VertexMeshStatic> &primitive,
        VirtualGeometryData &outData,
        const VirtualGeometryBuildConfig &config)
    {
        outData = {};

        if (primitive.vertices.empty() || primitive.indices.size() < 3u)
            return false;

        const size_t maxVerts = std::clamp<size_t>(config.maxVerticesPerCluster, 16u, 255u);
        const size_t maxTris = std::clamp<size_t>(config.maxTrianglesPerCluster, 16u, 128u);
        const size_t targetGroupSize = std::max<size_t>(config.targetGroupSize, 2u);
        const uint32_t maxLodLevels = std::clamp<uint32_t>(config.maxLodLevels, 1u, 16u);
        const float simplifyRatio = std::clamp(config.simplifyRatio, 0.25f, 0.75f);
        const float coneWeight = std::clamp(config.coneWeight, 0.0f, 1.0f);

        const auto &vertices = primitive.vertices;
        const size_t vertexCount = vertices.size();
        const float *posPtr = &vertices[0].position.x;
        constexpr size_t vertexStride = sizeof(VertexMeshStatic);

        // Position-only remap so seams across split UV/normal vertices are detected and locked consistently.
        std::vector<uint32_t> posRemap(vertexCount);
        meshopt_generatePositionRemap(posRemap.data(), posPtr, vertexCount, vertexStride);

        // Append meshlets built from `srcIndices` into `outData` and return their cluster IDs.
        auto appendClustersFromIndices = [&](
            const std::vector<uint32_t> &srcIndices,
            uint32_t lodLevel,
            float clusterLodError,
            const glm::vec3 *forcedLodBoundCenter,
            float forcedLodBoundRadius,
            uint32_t groupId) -> std::vector<uint32_t>
        {
            std::vector<uint32_t> createdIds;
            if (srcIndices.size() < 3u)
                return createdIds;

            const size_t maxMeshlets = meshopt_buildMeshletsBound(srcIndices.size(), maxVerts, maxTris);
            std::vector<meshopt_Meshlet> meshlets(maxMeshlets);
            std::vector<uint32_t> meshletVertices(srcIndices.size());
            std::vector<uint8_t> meshletTriangles(srcIndices.size());

            const size_t meshletCount = meshopt_buildMeshlets(
                meshlets.data(),
                meshletVertices.data(),
                meshletTriangles.data(),
                srcIndices.data(),
                srcIndices.size(),
                posPtr,
                vertexCount,
                vertexStride,
                maxVerts,
                maxTris,
                coneWeight);

            if (meshletCount == 0u)
                return createdIds;

            meshlets.resize(meshletCount);
            createdIds.reserve(meshletCount);

            for (const meshopt_Meshlet &m : meshlets)
            {
                if (m.triangle_count == 0u || m.vertex_count == 0u)
                    continue;

                meshopt_optimizeMeshlet(
                    meshletVertices.data() + m.vertex_offset,
                    meshletTriangles.data() + m.triangle_offset,
                    m.triangle_count,
                    m.vertex_count);

                const meshopt_Bounds bounds = meshopt_computeMeshletBounds(
                    meshletVertices.data() + m.vertex_offset,
                    meshletTriangles.data() + m.triangle_offset,
                    m.triangle_count,
                    posPtr,
                    vertexCount,
                    vertexStride);

                glm::vec3 aabbMin(std::numeric_limits<float>::max());
                glm::vec3 aabbMax(std::numeric_limits<float>::lowest());
                for (uint32_t v = 0u; v < m.vertex_count; ++v)
                {
                    const uint32_t vIdx = meshletVertices[m.vertex_offset + v];
                    const glm::vec3 &p = vertices[vIdx].position;
                    aabbMin = glm::min(aabbMin, p);
                    aabbMax = glm::max(aabbMax, p);
                }

                VirtualClusterGPU cluster{};
                cluster.boundCenter = glm::vec3(bounds.center[0], bounds.center[1], bounds.center[2]);
                cluster.boundRadius = bounds.radius;
                if (forcedLodBoundCenter)
                {
                    cluster.lodBoundCenter = *forcedLodBoundCenter;
                    cluster.lodBoundRadius = forcedLodBoundRadius;
                }
                else
                {
                    cluster.lodBoundCenter = cluster.boundCenter;
                    cluster.lodBoundRadius = cluster.boundRadius;
                }
                cluster.parentBoundCenter = cluster.lodBoundCenter;
                cluster.parentBoundRadius = cluster.lodBoundRadius;
                cluster.coneAxis = glm::vec3(bounds.cone_axis[0], bounds.cone_axis[1], bounds.cone_axis[2]);
                cluster.coneCutoff = bounds.cone_cutoff;
                cluster.aabbMin = aabbMin;
                cluster.aabbMax = aabbMax;
                cluster.vertexOffset = static_cast<uint32_t>(outData.clusterVertices.size());
                cluster.triangleOffset = static_cast<uint32_t>(outData.clusterTriangles.size());
                cluster.lodError = clusterLodError;
                cluster.parentError = std::numeric_limits<float>::max();
                cluster.vertexCount = m.vertex_count;
                cluster.triangleCount = m.triangle_count;
                cluster.lodLevel = lodLevel;
                cluster.groupId = groupId;
                cluster.meshMaxLod = 0u;

                outData.clusterVertices.insert(
                    outData.clusterVertices.end(),
                    meshletVertices.begin() + static_cast<ptrdiff_t>(m.vertex_offset),
                    meshletVertices.begin() + static_cast<ptrdiff_t>(m.vertex_offset + m.vertex_count));

                outData.clusterTriangles.insert(
                    outData.clusterTriangles.end(),
                    meshletTriangles.begin() + static_cast<ptrdiff_t>(m.triangle_offset),
                    meshletTriangles.begin() + static_cast<ptrdiff_t>(m.triangle_offset + m.triangle_count * 3u));

                const uint32_t id = static_cast<uint32_t>(outData.clusters.size());
                outData.clusters.push_back(cluster);
                createdIds.push_back(id);
            }

            return createdIds;
        };

        // Level 0 (leaf clusters)
        uint32_t nextGroupId = 0u;
        std::vector<uint32_t> currentLevel = appendClustersFromIndices(primitive.indices, 0u, 0.0f, nullptr, 0.0f, nextGroupId++);
        if (currentLevel.empty())
            return false;

        outData.leafClusterCount = static_cast<uint32_t>(currentLevel.size());
        outData.maxLodLevel = 0u;

        std::vector<unsigned char> locks(vertexCount, 0u);

        // Build bottom-up Cluster DAG using meshopt_partitionClusters + position-consistent inter-group boundary locking.
        for (uint32_t lod = 1u; lod < maxLodLevels && currentLevel.size() > 1u; ++lod)
        {
            const size_t levelClusterCount = currentLevel.size();

            // Flatten each cluster's position-remapped vertex indices for meshopt_partitionClusters.
            std::vector<uint32_t> flatClusterIndices;
            std::vector<uint32_t> clusterIndexCounts(levelClusterCount, 0u);
            size_t totalLevelIndices = 0u;
            for (size_t i = 0u; i < levelClusterCount; ++i)
            {
                const VirtualClusterGPU &c = outData.clusters[currentLevel[i]];
                clusterIndexCounts[i] = c.triangleCount * 3u;
                totalLevelIndices += clusterIndexCounts[i];
            }

            flatClusterIndices.reserve(totalLevelIndices);
            for (size_t i = 0u; i < levelClusterCount; ++i)
            {
                const VirtualClusterGPU &c = outData.clusters[currentLevel[i]];
                const uint32_t triIdxCount = c.triangleCount * 3u;
                for (uint32_t k = 0u; k < triIdxCount; ++k)
                {
                    const uint8_t localV = outData.clusterTriangles[c.triangleOffset + k];
                    const uint32_t origV = outData.clusterVertices[c.vertexOffset + localV];
                    flatClusterIndices.push_back(posRemap[origV]);
                }
            }

            std::vector<uint32_t> partitionIds(levelClusterCount, 0u);
            const size_t partitionCount = meshopt_partitionClusters(
                partitionIds.data(),
                flatClusterIndices.data(),
                flatClusterIndices.size(),
                clusterIndexCounts.data(),
                levelClusterCount,
                posPtr,
                vertexCount,
                vertexStride,
                targetGroupSize);

            if (partitionCount == 0u)
                break;

            std::vector<std::vector<uint32_t>> groups(partitionCount);
            for (size_t i = 0u; i < levelClusterCount; ++i)
            {
                if (partitionIds[i] < partitionCount)
                    groups[partitionIds[i]].push_back(currentLevel[i]);
            }

            // Lock inter-group boundary vertices consistently by canonical position (matches meshoptimizer clusterlod.h).
            std::fill(locks.begin(), locks.end(), 0u);
            for (const auto &group : groups)
            {
                if (group.empty())
                    continue;

                // Mark vertices already seen in a prior group as locked (bit 0).
                for (uint32_t cid : group)
                {
                    const VirtualClusterGPU &c = outData.clusters[cid];
                    const uint32_t triIdxCount = c.triangleCount * 3u;
                    for (uint32_t k = 0u; k < triIdxCount; ++k)
                    {
                        const uint8_t localV = outData.clusterTriangles[c.triangleOffset + k];
                        const uint32_t r = posRemap[outData.clusterVertices[c.vertexOffset + localV]];
                        locks[r] |= static_cast<unsigned char>(locks[r] >> 7u);
                    }
                }

                // Mark vertices as seen (bit 7).
                for (uint32_t cid : group)
                {
                    const VirtualClusterGPU &c = outData.clusters[cid];
                    const uint32_t triIdxCount = c.triangleCount * 3u;
                    for (uint32_t k = 0u; k < triIdxCount; ++k)
                    {
                        const uint8_t localV = outData.clusterTriangles[c.triangleOffset + k];
                        const uint32_t r = posRemap[outData.clusterVertices[c.vertexOffset + localV]];
                        locks[r] |= static_cast<unsigned char>(1u << 7u);
                    }
                }
            }
            for (size_t v = 0u; v < vertexCount; ++v)
            {
                locks[v] = static_cast<unsigned char>(locks[posRemap[v]] & 1u);
            }

            std::vector<uint32_t> nextLevel;
            const size_t prevTriTotal = totalLevelIndices / 3u;
            size_t nextTriTotal = 0u;

            for (const auto &group : groups)
            {
                if (group.empty())
                    continue;

                const uint32_t groupId = nextGroupId++;
                std::vector<uint32_t> groupIndices;
                std::vector<glm::vec4> childLodSpheres;
                childLodSpheres.reserve(group.size());

                float maxChildError = 0.0f;
                for (uint32_t cid : group)
                {
                    const VirtualClusterGPU &c = outData.clusters[cid];
                    maxChildError = std::max(maxChildError, c.lodError);
                    childLodSpheres.emplace_back(c.lodBoundCenter, c.lodBoundRadius);

                    const uint32_t triIdxCount = c.triangleCount * 3u;
                    for (uint32_t k = 0u; k < triIdxCount; ++k)
                    {
                        const uint8_t localV = outData.clusterTriangles[c.triangleOffset + k];
                        groupIndices.push_back(outData.clusterVertices[c.vertexOffset + localV]);
                    }
                }

                if (groupIndices.size() < 6u)
                    continue;

                // Parent group sphere strictly encloses all children's lodBound spheres.
                const meshopt_Bounds groupSphere = meshopt_computeSphereBounds(
                    &childLodSpheres[0].x,
                    childLodSpheres.size(),
                    sizeof(glm::vec4),
                    &childLodSpheres[0].w,
                    sizeof(glm::vec4));

                size_t targetIndexCount = static_cast<size_t>(static_cast<double>(groupIndices.size()) * static_cast<double>(simplifyRatio));
                targetIndexCount = std::max<size_t>((targetIndexCount / 3u) * 3u, 3u);

                std::vector<uint32_t> simplified(groupIndices.size());
                float simplifyError = 0.0f;
                const unsigned int baseSimplifyOptions =
                    meshopt_SimplifySparse |
                    meshopt_SimplifyErrorAbsolute;

                size_t simplifiedCount = meshopt_simplifyWithAttributes(
                    simplified.data(),
                    groupIndices.data(),
                    groupIndices.size(),
                    posPtr,
                    vertexCount,
                    vertexStride,
                    nullptr,
                    0u,
                    nullptr,
                    0u,
                    locks.data(),
                    targetIndexCount,
                    std::numeric_limits<float>::max(),
                    baseSimplifyOptions,
                    &simplifyError);

                // If stalled, retry once with Permissive while keeping inter-group boundary locks intact.
                if (simplifiedCount > static_cast<size_t>(static_cast<double>(groupIndices.size()) * 0.85))
                {
                    float permError = 0.0f;
                    const size_t permCount = meshopt_simplifyWithAttributes(
                        simplified.data(),
                        groupIndices.data(),
                        groupIndices.size(),
                        posPtr,
                        vertexCount,
                        vertexStride,
                        nullptr,
                        0u,
                        nullptr,
                        0u,
                        locks.data(),
                        targetIndexCount,
                        std::numeric_limits<float>::max(),
                        baseSimplifyOptions | meshopt_SimplifyPermissive,
                        &permError);
                    if (permCount >= 3u && permCount < simplifiedCount)
                    {
                        simplifiedCount = permCount;
                        simplifyError = permError;
                    }
                    else
                    {
                        // Restore locked simplification result when permissive didn't improve.
                        simplifiedCount = meshopt_simplifyWithAttributes(
                            simplified.data(),
                            groupIndices.data(),
                            groupIndices.size(),
                            posPtr,
                            vertexCount,
                            vertexStride,
                            nullptr,
                            0u,
                            nullptr,
                            0u,
                            locks.data(),
                            targetIndexCount,
                            std::numeric_limits<float>::max(),
                            baseSimplifyOptions,
                            &simplifyError);
                    }
                }

                // If still stalled, leave children as terminal roots (parentError == FLT_MAX) to avoid useless levels.
                if (simplifiedCount < 3u || simplifiedCount >= static_cast<size_t>(static_cast<double>(groupIndices.size()) * 0.92))
                    continue;

                simplified.resize(simplifiedCount);
                nextTriTotal += simplifiedCount / 3u;

                // Strictly monotonically increasing parent error guarantees crack-free DAG cuts.
                const float groupParentError = std::max(maxChildError * 1.0001f + 1e-5f, maxChildError + simplifyError);
                const glm::vec3 groupCenter(groupSphere.center[0], groupSphere.center[1], groupSphere.center[2]);
                const float groupRadius = groupSphere.radius;

                // Update every child cluster in this group with the shared parent error and parent group sphere.
                for (uint32_t cid : group)
                {
                    VirtualClusterGPU &child = outData.clusters[cid];
                    child.parentError = groupParentError;
                    child.parentBoundCenter = groupCenter;
                    child.parentBoundRadius = groupRadius;
                    child.groupId = groupId;
                }

                // Parent clusters inherit lodBound = groupSphere and lodError = groupParentError so
                // parent.selfErrorPx === child.parentErrorPx EXACTLY across all camera positions.
                std::vector<uint32_t> parentIds = appendClustersFromIndices(
                    simplified, lod, groupParentError, &groupCenter, groupRadius, groupId);
                nextLevel.insert(nextLevel.end(), parentIds.begin(), parentIds.end());
            }

            if (nextLevel.empty() || nextTriTotal >= prevTriTotal)
                break;

            outData.maxLodLevel = lod;
            currentLevel = std::move(nextLevel);
        }

        // Stamp final meshMaxLod on every cluster for accurate LOD heatmap visualization.
        for (VirtualClusterGPU &c : outData.clusters)
        {
            c.meshMaxLod = outData.maxLodLevel;
        }

        // Pad clusterTriangles to 4-byte alignment for safe HLSL StructuredBuffer<uint> loading.
        while ((outData.clusterTriangles.size() & 3u) != 0u)
            outData.clusterTriangles.push_back(0u);

        return outData.IsValid();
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
