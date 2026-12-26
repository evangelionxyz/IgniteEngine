// Copyright (c) 2026 Evangelion Manuhutu

#include "ignite_pch.hpp"

#include "gpu_scene_buffer.hpp"
#include "ignite/asset/asset_manager.hpp"
#include "ignite/core/device/device_manager.hpp"
#include "ignite/core/profiler/profiler.hpp"
#include "ignite/graphics/binding_cache.hpp"
#include "ignite/graphics/bindless_system.hpp"
#include "ignite/graphics/gpu_upload_sync.hpp"
#include "ignite/graphics/objects/mesh.hpp"
#include "ignite/graphics/renderer.hpp"
#include "ignite/graphics/texture.hpp"
#include "ignite/scene/component.hpp"
#include "ignite/scene/scene.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace ignite
{
    namespace
    {
        uint64_t HashMatrix(const glm::mat4 &m)
        {
            uint64_t h = 14695981039346656037ull;
            const auto *bytes = reinterpret_cast<const uint8_t *>(&m[0][0]);
            for (size_t i = 0; i < sizeof(glm::mat4); ++i)
            {
                h ^= bytes[i];
                h *= 1099511628211ull;
            }
            return h;
        }

        AABB TransformLocalAABB(const AABB &local, const glm::mat4 &m)
        {
            const glm::vec3 corners[8] = {
                { local.min.x, local.min.y, local.min.z },
                { local.max.x, local.min.y, local.min.z },
                { local.min.x, local.max.y, local.min.z },
                { local.max.x, local.max.y, local.min.z },
                { local.min.x, local.min.y, local.max.z },
                { local.max.x, local.min.y, local.max.z },
                { local.min.x, local.max.y, local.max.z },
                { local.max.x, local.max.y, local.max.z },
            };
            glm::vec3 wMin(std::numeric_limits<float>::max());
            glm::vec3 wMax(std::numeric_limits<float>::lowest());
            for (const glm::vec3 &c : corners)
            {
                const glm::vec3 wc = glm::vec3(m * glm::vec4(c, 1.0f));
                wMin = glm::min(wMin, wc);
                wMax = glm::max(wMax, wc);
            }
            return AABB::FromMinMax(wMin, wMax);
        }

        glm::vec3 SafeNorm(const glm::vec3 &v, const glm::vec3 &fallback)
        {
            const float lenSq = glm::dot(v, v);
            if (lenSq <= 1e-10f || !std::isfinite(lenSq))
                return fallback;
            return v * glm::inversesqrt(lenSq);
        }
    }

    GPUSceneBuffer::~GPUSceneBuffer()
    {
        Shutdown();
    }

    void GPUSceneBuffer::DestroyUploadBuffer(UploadBuffer &buf)
    {
        auto *dm = DeviceManager::GetInstance();
        if (dm && dm->GetDevice())
        {
            const auto &nri = dm->GetCoreInterface();
            if (buf.mapped && buf.buffer)
            {
                nri.UnmapBuffer(*buf.buffer);
            }
            if (buf.srv)
            {
                nri.DestroyDescriptor(buf.srv);
            }
            if (buf.buffer)
            {
                nri.DestroyBuffer(buf.buffer);
            }
        }
        buf = {};
    }

    void GPUSceneBuffer::Shutdown()
    {
        auto *dm = DeviceManager::GetInstance();
        if (dm && dm->GetDevice())
        {
            GPUUploadSync::DeviceWaitIdle(dm->GetDevice());
        }

        for (auto &set : m_FrameBuffers)
        {
            DestroyUploadBuffer(set.instances);
            DestroyUploadBuffer(set.cards);
            DestroyUploadBuffer(set.spatialCells);
            DestroyUploadBuffer(set.cellIndices);
        }
        Reset();
    }

    void GPUSceneBuffer::Reset()
    {
        m_Instances.clear();
        m_InstanceMeta.clear();
        m_Cards.clear();
        m_SpatialCells.clear();
        m_CellInstanceIndices.clear();
        m_DirtyWorldAABBs.clear();
        m_TerrainDesc = {};
        m_TrackedEntities.clear();
        m_TrackingFrame = 0;
    }

    bool GPUSceneBuffer::EnsureUploadBuffer(UploadBuffer &buf, uint64_t requiredBytes, uint32_t stride, const char *debugName)
    {
        if (requiredBytes == 0)
            requiredBytes = std::max<uint64_t>(stride, 16u);

        if (buf.buffer && buf.srv && buf.mapped && buf.byteCapacity >= requiredBytes)
            return true;

        auto *dm = DeviceManager::GetInstance();
        if (!dm || !dm->GetDevice())
            return false;

        if (buf.buffer)
        {
            GPUUploadSync::DeviceWaitIdle(dm->GetDevice());
            BindingCache::Clear();
            DestroyUploadBuffer(buf);
        }

        const uint64_t capacity = std::max<uint64_t>(requiredBytes, buf.byteCapacity > 0 ? buf.byteCapacity * 2u : requiredBytes);
        const auto &nri = dm->GetCoreInterface();
        nri::Device *device = dm->GetDevice();

        nri::BufferDesc desc = {};
        desc.size = capacity;
        desc.structureStride = stride;
        desc.usage = nri::BufferUsageBits::SHADER_RESOURCE;
        if (nri.CreateCommittedBuffer(*device, nri::MemoryLocation::HOST_UPLOAD, 1.0f, desc, buf.buffer) != nri::Result::SUCCESS || !buf.buffer)
        {
            buf.buffer = nullptr;
            return false;
        }
        nri.SetDebugName(reinterpret_cast<nri::Object *>(buf.buffer), debugName);

        nri::BufferViewDesc viewDesc = {};
        viewDesc.buffer = buf.buffer;
        viewDesc.type = nri::BufferView::STRUCTURED_BUFFER;
        viewDesc.offset = 0;
        viewDesc.size = capacity;
        viewDesc.structureStride = stride;
        if (nri.CreateBufferView(viewDesc, buf.srv) != nri::Result::SUCCESS || !buf.srv)
        {
            DestroyUploadBuffer(buf);
            return false;
        }

        buf.mapped = static_cast<uint8_t *>(nri.MapBuffer(*buf.buffer, 0, capacity));
        buf.byteCapacity = capacity;
        return buf.mapped != nullptr;
    }

    void GPUSceneBuffer::BuildSpatialGrid(const glm::vec3 &cameraPos)
    {
        const glm::vec3 cellSize = GetGridCellSize();
        const glm::vec3 worldExtent(kSCGISpatialWorldExtent, kSCGISpatialWorldExtent * 0.5f, kSCGISpatialWorldExtent);

        // Snap grid origin to cell boundaries so cells stay world-aligned across frames
        const glm::vec3 halfExtent = worldExtent * 0.5f;
        m_GridOrigin = glm::floor((cameraPos - halfExtent) / cellSize) * cellSize;

        m_SpatialCells.assign(kSCGISpatialCellCount, GPUSpatialCell{ 0u, 0u });
        m_CellInstanceIndices.clear();

        if (m_Instances.empty())
            return;

        // Two-pass counting sort into compact cell index list
        std::vector<uint32_t> counts(kSCGISpatialCellCount, 0u);

        auto getCellRange = [&](const AABB &box, glm::ivec3 &outMin, glm::ivec3 &outMax) -> bool
        {
            // Expand slightly so SDF surface neighborhood near cell borders still finds the instance
            const glm::vec3 pad = cellSize * 0.75f;
            const glm::vec3 relMin = (box.min - pad - m_GridOrigin) / cellSize;
            const glm::vec3 relMax = (box.max + pad - m_GridOrigin) / cellSize;
            outMin = glm::clamp(glm::ivec3(glm::floor(relMin)), glm::ivec3(0),
                glm::ivec3(static_cast<int>(kSCGISpatialGridX) - 1, static_cast<int>(kSCGISpatialGridY) - 1, static_cast<int>(kSCGISpatialGridZ) - 1));
            outMax = glm::clamp(glm::ivec3(glm::floor(relMax)), glm::ivec3(0),
                glm::ivec3(static_cast<int>(kSCGISpatialGridX) - 1, static_cast<int>(kSCGISpatialGridY) - 1, static_cast<int>(kSCGISpatialGridZ) - 1));
            if (relMax.x < 0.0f || relMax.y < 0.0f || relMax.z < 0.0f)
                return false;
            if (relMin.x >= static_cast<float>(kSCGISpatialGridX) ||
                relMin.y >= static_cast<float>(kSCGISpatialGridY) ||
                relMin.z >= static_cast<float>(kSCGISpatialGridZ))
                return false;
            return true;
        };

        auto cellIndex = [](int x, int y, int z) -> uint32_t
        {
            return (static_cast<uint32_t>(z) * kSCGISpatialGridY + static_cast<uint32_t>(y)) * kSCGISpatialGridX + static_cast<uint32_t>(x);
        };

        for (uint32_t i = 0; i < m_Instances.size(); ++i)
        {
            const AABB box = AABB::FromMinMax(m_Instances[i].worldBoundsMin, m_Instances[i].worldBoundsMax);
            glm::ivec3 cMin, cMax;
            if (!getCellRange(box, cMin, cMax))
                continue;
            for (int z = cMin.z; z <= cMax.z; ++z)
            {
                for (int y = cMin.y; y <= cMax.y; ++y)
                {
                    for (int x = cMin.x; x <= cMax.x; ++x)
                    {
                        ++counts[cellIndex(x, y, z)];
                    }
                }
            }
        }

        uint32_t runningOffset = 0u;
        for (uint32_t c = 0; c < kSCGISpatialCellCount; ++c)
        {
            const uint32_t capped = std::min<uint32_t>(counts[c], 64u);
            m_SpatialCells[c].instanceOffset = runningOffset;
            m_SpatialCells[c].instanceCount = 0u;
            runningOffset = std::min<uint32_t>(runningOffset + capped, kMaxCellIndices);
        }

        m_CellInstanceIndices.resize(std::max<uint32_t>(runningOffset, 1u), 0u);
        for (uint32_t i = 0; i < m_Instances.size(); ++i)
        {
            const AABB box = AABB::FromMinMax(m_Instances[i].worldBoundsMin, m_Instances[i].worldBoundsMax);
            glm::ivec3 cMin, cMax;
            if (!getCellRange(box, cMin, cMax))
                continue;
            for (int z = cMin.z; z <= cMax.z; ++z)
            {
                for (int y = cMin.y; y <= cMax.y; ++y)
                {
                    for (int x = cMin.x; x <= cMax.x; ++x)
                    {
                        GPUSpatialCell &cell = m_SpatialCells[cellIndex(x, y, z)];
                        if (cell.instanceCount < 64u && (cell.instanceOffset + cell.instanceCount) < m_CellInstanceIndices.size())
                        {
                            m_CellInstanceIndices[cell.instanceOffset + cell.instanceCount] = i;
                            ++cell.instanceCount;
                        }
                    }
                }
            }
        }
    }

    void GPUSceneBuffer::Update(Scene *scene, AssetManager *assetManager, const glm::vec3 &cameraPos, uint32_t frameSlot, bool uploadToGPU)
    {
        IGN_PROFILE_FUNCTION();

        m_Instances.clear();
        m_InstanceMeta.clear();
        m_Cards.clear();
        m_DirtyWorldAABBs.clear();
        m_TerrainDesc = {};
        ++m_TrackingFrame;

        if (!scene || !scene->registry)
        {
            BuildSpatialGrid(cameraPos);
            return;
        }

        auto staticMeshView = scene->registry->view<TransformComponent, RenderingComponent, StaticMeshComponent>();
        for (entt::entity e : staticMeshView)
        {
            if (m_Instances.size() >= kMaxInstances)
                break;

            const auto &[tr, rc, smc] = staticMeshView.get<TransformComponent, RenderingComponent, StaticMeshComponent>(e);
            if (!rc.visible || !rc.contributeGI || smc.handle == AssetHandle(0))
                continue;

            Ref<StaticMesh> mesh;
            if (Renderer::IsDefaultMeshHandle(smc.handle))
                mesh = Renderer::GetDefaultMeshByHandle(smc.handle);
            else if (assetManager)
                mesh = assetManager->GetAsset<StaticMesh>(smc.handle);

            if (!mesh)
                continue;

            const glm::mat4 worldMat = tr.world.GetMatrix();
            const float det = glm::determinant(glm::mat3(worldMat));
            if (std::abs(det) <= 1e-8f || !std::isfinite(det))
                continue;

            const glm::mat4 invWorldMat = glm::inverse(worldMat);
            const AABB localAABB = IsAABBValid(mesh->localAABB) ? mesh->localAABB : mesh->CalculateLocalAABB();
            const AABB worldAABB = TransformLocalAABB(localAABB, worldMat);

            const float sx = glm::length(glm::vec3(worldMat[0]));
            const float sy = glm::length(glm::vec3(worldMat[1]));
            const float sz = glm::length(glm::vec3(worldMat[2]));
            const float worldScaleMin = std::max(std::min({ sx, sy, sz }), 1e-4f);

            const uint64_t uuid = scene->registry->all_of<IDComponent>(e)
                ? static_cast<uint64_t>(scene->registry->get<IDComponent>(e).uuid)
                : static_cast<uint64_t>(static_cast<uint32_t>(e));
            const uint64_t txHash = HashMatrix(worldMat);

            bool dirty = false;
            auto it = m_TrackedEntities.find(uuid);
            if (it == m_TrackedEntities.end())
            {
                dirty = true;
                m_DirtyWorldAABBs.push_back(worldAABB);
                m_TrackedEntities.emplace(uuid, TrackedEntityState{ worldAABB, txHash, static_cast<uint64_t>(smc.handle), m_TrackingFrame });
            }
            else
            {
                if (it->second.transformHash != txHash || it->second.meshHandle != static_cast<uint64_t>(smc.handle))
                {
                    dirty = true;
                    m_DirtyWorldAABBs.push_back(it->second.prevWorldAABB);
                    m_DirtyWorldAABBs.push_back(worldAABB);
                    it->second.prevWorldAABB = worldAABB;
                    it->second.transformHash = txHash;
                    it->second.meshHandle = static_cast<uint64_t>(smc.handle);
                }
                it->second.lastSeenFrame = m_TrackingFrame;
            }

            // Lazily upload Mesh SDF 3D texture when running with a GPU device
            uint32_t sdfBindlessIdx = kSCGIInvalidIndex;
            if (uploadToGPU && mesh->GetMeshSDF().IsValid())
            {
                if (Ref<Texture> sdfTex = mesh->EnsureMeshSDFTexture())
                {
                    const uint32_t idx = sdfTex->GetBindlessIndex();
                    if (idx != kSCGIInvalidIndex && idx > 0u)
                        sdfBindlessIdx = idx;
                }
            }

            const uint32_t instIdx = static_cast<uint32_t>(m_Instances.size());
            const auto &localCards = mesh->GetSurfaceCacheCards();
            const uint32_t cardOffset = static_cast<uint32_t>(m_Cards.size());
            uint32_t cardCount = 0u;

            for (const MeshCardLocalDesc &lc : localCards)
            {
                if (m_Cards.size() >= kMaxCards)
                    break;

                GPUCardDesc gc{};
                gc.worldCenter = glm::vec3(worldMat * glm::vec4(lc.localCenter, 1.0f));
                const glm::vec3 axW = glm::vec3(worldMat * glm::vec4(lc.localAxisX, 0.0f));
                const glm::vec3 ayW = glm::vec3(worldMat * glm::vec4(lc.localAxisY, 0.0f));
                const glm::vec3 azW = glm::vec3(worldMat * glm::vec4(lc.localAxisZ, 0.0f));
                gc.extentX = std::max(lc.extentX * glm::length(axW), 1e-3f);
                gc.extentY = std::max(lc.extentY * glm::length(ayW), 1e-3f);
                gc.extentZ = std::max(lc.extentZ * glm::length(azW), 1e-3f);
                gc.axisX = SafeNorm(axW, glm::vec3(1.0f, 0.0f, 0.0f));
                gc.axisY = SafeNorm(ayW, glm::vec3(0.0f, 1.0f, 0.0f));
                gc.axisZ = SafeNorm(azW, glm::vec3(0.0f, 0.0f, 1.0f));
                gc.instanceIndex = instIdx;
                gc.flags = dirty ? kSCGICardFlagDirty : 0u;
                m_Cards.push_back(gc);
                ++cardCount;
            }

            GPUSceneInstance gpuInst{};
            gpuInst.worldMatrix = worldMat;
            gpuInst.invWorldMatrix = invWorldMat;
            gpuInst.worldBoundsMin = worldAABB.min;
            gpuInst.meshCardOffset = cardOffset;
            gpuInst.worldBoundsMax = worldAABB.max;
            gpuInst.meshCardCount = cardCount;
            gpuInst.sdfBoundsMin = mesh->GetMeshSDF().header.localBoundsMin;
            gpuInst.sdfTextureIndex = sdfBindlessIdx;
            gpuInst.sdfBoundsMax = mesh->GetMeshSDF().header.localBoundsMax;
            gpuInst.sdfMaxDistance = mesh->GetMeshSDF().header.maxDistance;
            gpuInst.worldScaleMin = worldScaleMin;
            gpuInst.entityId = static_cast<uint32_t>(uuid & 0xFFFFFFFFull);
            gpuInst.instanceFlags = (rc.mobility == EntityMobility::Movable)
                ? kSCGICardInstanceFlagMovable
                : kSCGICardInstanceFlagStatic;

            m_Instances.push_back(gpuInst);
            m_InstanceMeta.push_back(SCGIInstanceMeta{
                e, uuid, static_cast<uint64_t>(smc.handle), mesh.get(), &smc,
                cardOffset, cardCount, (rc.mobility == EntityMobility::Movable), dirty
            });
        }

        // Remove despawned entities and mark their previous bounds dirty so SDF erases them
        for (auto it = m_TrackedEntities.begin(); it != m_TrackedEntities.end();)
        {
            if (it->second.lastSeenFrame != m_TrackingFrame)
            {
                m_DirtyWorldAABBs.push_back(it->second.prevWorldAABB);
                it = m_TrackedEntities.erase(it);
            }
            else
            {
                ++it;
            }
        }

        // Active terrain heightfield SDF metadata (uses first visible contributeGI terrain)
        auto terrainView = scene->registry->view<TransformComponent, RenderingComponent, TerrainComponent>();
        for (entt::entity e : terrainView)
        {
            const auto &[tr, rc, tc] = terrainView.get<TransformComponent, RenderingComponent, TerrainComponent>(e);
            if (!rc.visible || !rc.contributeGI || !tc.data || tc.data->heightmap.empty())
                continue;

            const float half = tc.worldSize * 0.5f;
            m_TerrainDesc.worldOrigin = tr.world.translation - glm::vec3(half, 0.0f, half);
            m_TerrainDesc.worldSize = tc.worldSize;
            m_TerrainDesc.maxHeight = tc.maxHeight;
            m_TerrainDesc.heightmapTexIndex = (tc.heightmapTexture && tc.heightmapTexture->GetBindlessIndex() != kSCGIInvalidIndex)
                ? tc.heightmapTexture->GetBindlessIndex()
                : kSCGIInvalidIndex;
            m_TerrainDesc.splat0TexIndex = (tc.splatTexture0 && tc.splatTexture0->GetBindlessIndex() != kSCGIInvalidIndex)
                ? tc.splatTexture0->GetBindlessIndex()
                : kSCGIInvalidIndex;
            m_TerrainDesc.splat1TexIndex = (tc.splatTexture1 && tc.splatTexture1->GetBindlessIndex() != kSCGIInvalidIndex)
                ? tc.splatTexture1->GetBindlessIndex()
                : kSCGIInvalidIndex;
            m_TerrainDesc.valid = (m_TerrainDesc.heightmapTexIndex != kSCGIInvalidIndex && m_TerrainDesc.heightmapTexIndex > 0u) ? 1u : 0u;
            break;
        }

        if (uploadToGPU && BindlessSystem::HasPendingWrites())
        {
            BindlessSystem::FlushPendingWrites();
        }

        BuildSpatialGrid(cameraPos);

        if (!uploadToGPU)
            return;

        const uint32_t slot = frameSlot % kFramesInFlight;
        FrameBufferSet &fbs = m_FrameBuffers[slot];

        if (EnsureUploadBuffer(fbs.instances, std::max<size_t>(m_Instances.size(), 1u) * sizeof(GPUSceneInstance), sizeof(GPUSceneInstance), "[SCGI GPUSceneInstances]"))
        {
            if (!m_Instances.empty())
                std::memcpy(fbs.instances.mapped, m_Instances.data(), m_Instances.size() * sizeof(GPUSceneInstance));
        }

        if (EnsureUploadBuffer(fbs.cards, std::max<size_t>(m_Cards.size(), 1u) * sizeof(GPUCardDesc), sizeof(GPUCardDesc), "[SCGI GPUCardDescs]"))
        {
            if (!m_Cards.empty())
                std::memcpy(fbs.cards.mapped, m_Cards.data(), m_Cards.size() * sizeof(GPUCardDesc));
        }

        if (EnsureUploadBuffer(fbs.spatialCells, m_SpatialCells.size() * sizeof(GPUSpatialCell), sizeof(GPUSpatialCell), "[SCGI SpatialCells]"))
        {
            if (!m_SpatialCells.empty())
                std::memcpy(fbs.spatialCells.mapped, m_SpatialCells.data(), m_SpatialCells.size() * sizeof(GPUSpatialCell));
        }

        if (EnsureUploadBuffer(fbs.cellIndices, std::max<size_t>(m_CellInstanceIndices.size(), 1u) * sizeof(uint32_t), sizeof(uint32_t), "[SCGI CellInstanceIndices]"))
        {
            if (!m_CellInstanceIndices.empty())
                std::memcpy(fbs.cellIndices.mapped, m_CellInstanceIndices.data(), m_CellInstanceIndices.size() * sizeof(uint32_t));
        }
    }

    void GPUSceneBuffer::UploadCards(uint32_t frameSlot)
    {
        const uint32_t slot = frameSlot % kFramesInFlight;
        FrameBufferSet &fbs = m_FrameBuffers[slot];
        if (m_Cards.empty())
            return;
        if (EnsureUploadBuffer(fbs.cards, m_Cards.size() * sizeof(GPUCardDesc), sizeof(GPUCardDesc), "[SCGI GPUCardDescs]"))
        {
            std::memcpy(fbs.cards.mapped, m_Cards.data(), m_Cards.size() * sizeof(GPUCardDesc));
        }
    }

    nri::Descriptor *GPUSceneBuffer::GetInstanceSRV(uint32_t frameSlot) const
    {
        return m_FrameBuffers[frameSlot % kFramesInFlight].instances.srv;
    }

    nri::Descriptor *GPUSceneBuffer::GetCardSRV(uint32_t frameSlot) const
    {
        return m_FrameBuffers[frameSlot % kFramesInFlight].cards.srv;
    }

    nri::Descriptor *GPUSceneBuffer::GetSpatialCellSRV(uint32_t frameSlot) const
    {
        return m_FrameBuffers[frameSlot % kFramesInFlight].spatialCells.srv;
    }

    nri::Descriptor *GPUSceneBuffer::GetCellIndexSRV(uint32_t frameSlot) const
    {
        return m_FrameBuffers[frameSlot % kFramesInFlight].cellIndices.srv;
    }

    bool GPUSceneBuffer::HasGPUBuffers(uint32_t frameSlot) const
    {
        const FrameBufferSet &fbs = m_FrameBuffers[frameSlot % kFramesInFlight];
        return fbs.instances.srv && fbs.cards.srv && fbs.spatialCells.srv && fbs.cellIndices.srv;
    }
}
