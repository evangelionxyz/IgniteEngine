// Copyright (c) 2026 Evangelion Manuhutu
#include "ignite_pch.hpp"
#include "terrain_renderer.hpp"
#include "ignite/scene/component.hpp"
#include "ignite/core/logger.hpp"
#include "ignite/graphics/texture.hpp"
#include "ignite/graphics/bindless_system.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

namespace ignite
{
    void TerrainRenderer::Init()
    {
    }

    void TerrainRenderer::BuildChunkLODIndices(
        uint32_t chunkResX,
        uint32_t chunkResZ,
        uint32_t lodLevel,
        std::vector<uint32_t> &outIndices)
    {
        outIndices.clear();
        if (chunkResX < 2 || chunkResZ < 2)
            return;

        const uint32_t stride = std::min(1u << lodLevel, std::min(chunkResX - 1u, chunkResZ - 1u));
        const uint32_t effStride = std::max(1u, stride);

        std::vector<uint32_t> xs;
        std::vector<uint32_t> zs;
        for (uint32_t x = 0; x < chunkResX - 1u; x += effStride) xs.push_back(x);
        xs.push_back(chunkResX - 1u);
        for (uint32_t z = 0; z < chunkResZ - 1u; z += effStride) zs.push_back(z);
        zs.push_back(chunkResZ - 1u);

        outIndices.reserve((xs.size() - 1u) * (zs.size() - 1u) * 6u);

        for (size_t iz = 0; iz + 1 < zs.size(); ++iz)
        {
            const uint32_t z0 = zs[iz];
            const uint32_t z1 = zs[iz + 1];
            for (size_t ix = 0; ix + 1 < xs.size(); ++ix)
            {
                const uint32_t x0 = xs[ix];
                const uint32_t x1 = xs[ix + 1];

                const uint32_t i0 = z0 * chunkResX + x0;
                const uint32_t i1 = z0 * chunkResX + x1;
                const uint32_t i2 = z1 * chunkResX + x1;
                const uint32_t i3 = z1 * chunkResX + x0;

                outIndices.push_back(i0);
                outIndices.push_back(i2);
                outIndices.push_back(i1);

                outIndices.push_back(i0);
                outIndices.push_back(i3);
                outIndices.push_back(i2);
            }
        }
    }

    uint32_t TerrainRenderer::SelectChunkLOD(
        const TerrainChunk &chunk,
        const glm::mat4 &worldTransform,
        const glm::vec3 &cameraPos,
        float viewportHeight,
        float fovYRadians,
        float maxPixelError,
        float lodBias,
        uint32_t maxLodLevels,
        uint32_t prevLod)
    {
        const uint32_t maxLod = std::min(std::max(1u, maxLodLevels), kMaxTerrainLods) - 1u;
        if (maxLod == 0u)
            return 0u;

        const AABB worldBounds = chunk.bounds.Transform(worldTransform);
        const glm::vec3 closestPt = glm::clamp(cameraPos, worldBounds.min, worldBounds.max);
        const float dist = std::max(0.5f, glm::length(cameraPos - closestPt));

        const float tanHalfFov = std::max(0.05f, std::tan(fovYRadians * 0.5f));
        const float projFactor = std::max(1.0f, viewportHeight) / (2.0f * tanHalfFov);
        const float effectiveMaxErr = std::max(0.25f, maxPixelError * std::pow(2.0f, -lodBias));

        uint32_t chosen = maxLod;
        for (uint32_t l = 0; l <= maxLod; ++l)
        {
            const float errPx = (chunk.lodGeometricError[l] * projFactor) / dist;
            // Apply 10% hysteresis when keeping previous LOD to prevent popping
            const float threshold = (l == prevLod) ? (effectiveMaxErr * 1.10f) : effectiveMaxErr;
            if (errPx <= threshold)
            {
                chosen = l;
            }
            else
            {
                break;
            }
        }

        return std::min(chosen, maxLod);
    }

    static void PopulateChunkVertices(const TerrainComponent &comp, uint32_t startX, uint32_t endX, uint32_t startZ, uint32_t endZ, std::vector<VertexMeshStatic> &outVertices)
    {
        const uint32_t res = std::max(2u, comp.resolution);
        const float step = comp.worldSize / static_cast<float>(res - 1u);
        const float halfSize = comp.worldSize * 0.5f;
        const uint32_t chunkResX = endX - startX + 1u;
        const uint32_t chunkResZ = endZ - startZ + 1u;

        outVertices.clear();
        outVertices.reserve(static_cast<size_t>(chunkResX) * static_cast<size_t>(chunkResZ));

        for (uint32_t z = startZ; z <= endZ; ++z)
        {
            for (uint32_t x = startX; x <= endX; ++x)
            {
                VertexMeshStatic vert;
                const float posX = static_cast<float>(x) * step - halfSize;
                const float posZ = static_cast<float>(z) * step - halfSize;
                const float posY = comp.data ? comp.data->GetHeight(x, z) * comp.maxHeight : 0.0f;

                const float hL = comp.data ? comp.data->GetHeight(x > 0 ? x - 1 : x, z) : 0.0f;
                const float hR = comp.data ? comp.data->GetHeight(x < res - 1 ? x + 1 : x, z) : 0.0f;
                const float hD = comp.data ? comp.data->GetHeight(x, z > 0 ? z - 1 : z) : 0.0f;
                const float hU = comp.data ? comp.data->GetHeight(x, z < res - 1 ? z + 1 : z) : 0.0f;

                const glm::vec3 normal = glm::normalize(glm::vec3((hL - hR) * comp.maxHeight, 2.0f * step, (hD - hU) * comp.maxHeight));
                glm::vec3 rawTangent(1.0f, 0.0f, 0.0f);
                rawTangent -= normal * glm::dot(normal, rawTangent);
                const glm::vec3 tangent = glm::length(rawTangent) > 1e-5f
                    ? glm::normalize(rawTangent)
                    : glm::normalize(glm::cross(glm::vec3(0.0f, 0.0f, 1.0f), normal));
                const glm::vec3 bitangent = glm::normalize(glm::cross(normal, tangent));

                vert.position = glm::vec3(posX, posY, posZ);
                vert.normal = normal;
                vert.tangent = tangent;
                vert.bitangent = bitangent;
                vert.uv = glm::vec2(static_cast<float>(x) / static_cast<float>(res - 1u), static_cast<float>(z) / static_cast<float>(res - 1u));
                vert.color = glm::vec4(1.0f);

                outVertices.push_back(vert);
            }
        }
    }

    void TerrainRenderer::EnsureGPUTextures(TerrainComponent &comp)
    {
        auto *dm = DeviceManager::GetInstance();
        if (!dm || !dm->GetDevice() || !comp.data)
            return;

        const uint32_t res = std::max(2u, comp.data->resolution);
        const uint32_t splatRes = comp.data->splatResolution > 0 ? comp.data->splatResolution : res;

        if (!comp.heightmapTexture || static_cast<uint32_t>(comp.heightmapTexture->GetWidth()) != res)
        {
            TextureCreateInfo info;
            info.width = res;
            info.height = res;
            info.format = nri::Format::R16_UNORM;
            info.bindless = true;
            info.samplerLinearFiltering = true;
            comp.heightmapTexture = Texture::Create(info, "TerrainHeightmap");
        }

        if (!comp.splatTexture0 || static_cast<uint32_t>(comp.splatTexture0->GetWidth()) != splatRes)
        {
            TextureCreateInfo info;
            info.width = splatRes;
            info.height = splatRes;
            info.format = nri::Format::RGBA8_UNORM;
            info.bindless = true;
            info.samplerLinearFiltering = true;
            comp.splatTexture0 = Texture::Create(info, "TerrainSplat0");
            comp.splatTexture1 = Texture::Create(info, "TerrainSplat1");
        }

        if (!comp.foliageMaskTexture || static_cast<uint32_t>(comp.foliageMaskTexture->GetWidth()) != splatRes)
        {
            TextureCreateInfo info;
            info.width = splatRes;
            info.height = splatRes;
            info.format = nri::Format::R8_UNORM;
            info.bindless = true;
            info.samplerLinearFiltering = true;
            comp.foliageMaskTexture = Texture::Create(info, "TerrainFoliageMask");
        }
    }

    void TerrainRenderer::UploadGPUTextures(TerrainComponent &comp, bool uploadHeight, bool uploadSplat, bool uploadFoliage)
    {
        auto *dm = DeviceManager::GetInstance();
        if (!dm || !dm->GetDevice() || !comp.data)
            return;

        EnsureGPUTextures(comp);

        const uint32_t res = std::max(2u, comp.data->resolution);
        const uint32_t splatRes = comp.data->splatResolution > 0 ? comp.data->splatResolution : res;

        if (uploadHeight && comp.heightmapTexture && comp.data->heightmap.size() == static_cast<size_t>(res) * res)
        {
            std::vector<uint16_t> quantized(comp.data->heightmap.size());
            for (size_t i = 0; i < quantized.size(); ++i)
            {
                quantized[i] = static_cast<uint16_t>(std::clamp(comp.data->heightmap[i], 0.0f, 1.0f) * 65535.0f + 0.5f);
            }
            if (comp.heightmapTexture->UploadRawData(quantized.data(), res * sizeof(uint16_t), res * res * sizeof(uint16_t)))
                comp.heightmapTexture->SetReadyFlag(true);
        }

        if (uploadSplat && comp.splatTexture0 && comp.data->splatMap0.size() == static_cast<size_t>(splatRes) * splatRes * 4u)
        {
            if (comp.splatTexture0->UploadRawData(comp.data->splatMap0.data(), splatRes * 4u, splatRes * splatRes * 4u))
                comp.splatTexture0->SetReadyFlag(true);
        }

        if (uploadSplat && comp.splatTexture1 && comp.data->splatMap1.size() == static_cast<size_t>(splatRes) * splatRes * 4u)
        {
            if (comp.splatTexture1->UploadRawData(comp.data->splatMap1.data(), splatRes * 4u, splatRes * splatRes * 4u))
                comp.splatTexture1->SetReadyFlag(true);
        }

        if (uploadFoliage && comp.foliageMaskTexture && comp.data->foliageMask.size() == static_cast<size_t>(splatRes) * splatRes)
        {
            if (comp.foliageMaskTexture->UploadRawData(comp.data->foliageMask.data(), splatRes, splatRes * splatRes))
                comp.foliageMaskTexture->SetReadyFlag(true);
        }

        if (BindlessSystem::HasPendingWrites())
        {
            BindlessSystem::FlushPendingWrites();
        }
    }

    void TerrainRenderer::RebuildMesh(nri::CommandBuffer *cmd, TerrainComponent &comp, const glm::mat4 &worldTransform)
    {
        (void)worldTransform;
        uint32_t res = std::max(2u, comp.resolution);
        uint32_t chunkCount = std::max(1u, comp.chunkCount);

        if (comp.data)
        {
            if (comp.data->splatMap0.empty() || comp.data->splatResolution == 0)
            {
                comp.data->InitSplatAndMasks(res);
            }
            if (comp.data->layers.empty())
            {
                comp.data->InitDefaultLayers();
            }
        }

        comp.chunks.clear();
        comp.chunks.reserve(static_cast<size_t>(chunkCount) * static_cast<size_t>(chunkCount));

        const uint32_t lodCount = std::min(std::max(1u, comp.lodLevels), kMaxTerrainLods);

        for (uint32_t cz = 0; cz < chunkCount; ++cz)
        {
            for (uint32_t cx = 0; cx < chunkCount; ++cx)
            {
                uint32_t startX = cx * (res - 1u) / chunkCount;
                uint32_t endX = (cx == chunkCount - 1u) ? (res - 1u) : (cx + 1u) * (res - 1u) / chunkCount;
                uint32_t startZ = cz * (res - 1u) / chunkCount;
                uint32_t endZ = (cz == chunkCount - 1u) ? (res - 1u) : (cz + 1u) * (res - 1u) / chunkCount;

                uint32_t chunkResX = endX - startX + 1u;
                uint32_t chunkResZ = endZ - startZ + 1u;

                std::vector<VertexMeshStatic> vertices;
                PopulateChunkVertices(comp, startX, endX, startZ, endZ, vertices);

                std::vector<uint32_t> lod0Indices;
                BuildChunkLODIndices(chunkResX, chunkResZ, 0u, lod0Indices);

                TerrainChunk chunk;
                chunk.gridX = cx;
                chunk.gridZ = cz;
                chunk.startX = startX;
                chunk.endX = endX;
                chunk.startZ = startZ;
                chunk.endZ = endZ;
                chunk.chunkResolution = chunkResX;
                chunk.lodLevel = 0;
                chunk.activeLod = 0;

                if (comp.data)
                {
                    comp.data->ComputeChunkMetrics(startX, endX, startZ, endZ,
                        chunk.bounds, chunk.normalConeAxis, chunk.normalConeSinAngle, chunk.lodGeometricError);
                }
                else
                {
                    glm::vec3 minPos(std::numeric_limits<float>::max());
                    glm::vec3 maxPos(std::numeric_limits<float>::lowest());
                    for (const auto &v : vertices)
                    {
                        minPos = glm::min(minPos, v.position);
                        maxPos = glm::max(maxPos, v.position);
                    }
                    chunk.bounds.min = minPos;
                    chunk.bounds.max = maxPos;
                }

                chunk.primitive = MeshPrimitive<VertexMeshStatic>::Create(vertices, lod0Indices);
                if (cmd)
                {
                    chunk.primitive->WriteBuffer(cmd);
                }

                chunk.lodIndexCounts[0] = static_cast<uint32_t>(lod0Indices.size());
                chunk.lodIndexBuffers[0] = chunk.primitive->indexBuffer;

                for (uint32_t lod = 1; lod < lodCount; ++lod)
                {
                    std::vector<uint32_t> lodIndices;
                    BuildChunkLODIndices(chunkResX, chunkResZ, lod, lodIndices);
                    chunk.lodIndexCounts[lod] = static_cast<uint32_t>(lodIndices.size());
                    if (cmd && !lodIndices.empty())
                    {
                        chunk.lodIndexBuffers[lod] = IndexBuffer::Create(lodIndices.size() * sizeof(uint32_t), "TerrainLODIndexBuffer");
                        chunk.lodIndexBuffers[lod]->SetData(cmd, lodIndices.data(), lodIndices.size() * sizeof(uint32_t));
                    }
                }

                chunk.gpuBuffersDirty = false;
                chunk.boundsDirty = false;

                comp.chunks.push_back(std::move(chunk));
            }
        }

        if (cmd)
        {
            UploadGPUTextures(comp, true, true, true);
        }

        if (comp.data)
        {
            comp.data->ClearDirtyFlags();
        }
        comp.gpuInitialized = true;
    }

    void TerrainRenderer::UpdateDirtyChunks(nri::CommandBuffer *cmd, TerrainComponent &comp)
    {
        if (!comp.data)
            return;

        const bool heightDirty = comp.data->dirtyHeightRect.valid;
        const bool splatDirty = comp.data->dirtySplatRect.valid;
        const bool foliageDirty = comp.data->dirtyFoliageRect.valid;

        if (!heightDirty && !splatDirty && !foliageDirty)
            return;

        if (heightDirty)
        {
            const auto &rect = comp.data->dirtyHeightRect;
            // Expand by 1 texel for central-difference normal neighbors
            const uint32_t rMinX = rect.minX > 0 ? rect.minX - 1u : 0u;
            const uint32_t rMinZ = rect.minZ > 0 ? rect.minZ - 1u : 0u;
            const uint32_t rMaxX = rect.maxX + 1u;
            const uint32_t rMaxZ = rect.maxZ + 1u;

            for (auto &chunk : comp.chunks)
            {
                const bool overlaps = !(chunk.endX < rMinX || chunk.startX > rMaxX || chunk.endZ < rMinZ || chunk.startZ > rMaxZ);
                if (!overlaps)
                    continue;

                comp.data->ComputeChunkMetrics(chunk.startX, chunk.endX, chunk.startZ, chunk.endZ,
                    chunk.bounds, chunk.normalConeAxis, chunk.normalConeSinAngle, chunk.lodGeometricError);

                if (chunk.primitive)
                {
                    PopulateChunkVertices(comp, chunk.startX, chunk.endX, chunk.startZ, chunk.endZ, chunk.primitive->vertices);
                    if (cmd && chunk.primitive->vertexBuffer)
                    {
                        chunk.primitive->vertexBuffer->SetData(
                            cmd,
                            chunk.primitive->vertices.data(),
                            chunk.primitive->vertices.size() * sizeof(VertexMeshStatic));
                    }
                }
                chunk.gpuBuffersDirty = false;
                chunk.boundsDirty = false;
            }
        }

        if (cmd)
        {
            UploadGPUTextures(comp, heightDirty, splatDirty, foliageDirty);
        }

        comp.data->ClearDirtyFlags();
    }

    void TerrainRenderer::SyncGPU(nri::CommandBuffer *cmd, TerrainComponent &comp, const glm::mat4 &worldTransform)
    {
        if (!comp.gpuInitialized || comp.chunks.empty())
        {
            RebuildMesh(cmd, comp, worldTransform);
            return;
        }

        UpdateDirtyChunks(cmd, comp);
    }
}
