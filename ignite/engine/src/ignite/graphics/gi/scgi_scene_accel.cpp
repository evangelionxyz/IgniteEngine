// Copyright (c) 2026 Evangelion Manuhutu

#include "ignite_pch.hpp"

#include "scgi_scene_accel.hpp"
#include "ignite/asset/asset_manager.hpp"
#include "ignite/core/device/device_manager.hpp"
#include "ignite/core/logger.hpp"
#include "ignite/core/profiler/profiler.hpp"
#include "ignite/graphics/binding_cache.hpp"
#include "ignite/graphics/bindless_system.hpp"
#include "ignite/graphics/gpu_upload_sync.hpp"
#include "ignite/graphics/objects/material.hpp"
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
        void Mat4ToRowMajor3x4(const glm::mat4 &m, float out[3][4])
        {
            // GLM is column-major: m[col][row]
            out[0][0] = m[0][0]; out[0][1] = m[1][0]; out[0][2] = m[2][0]; out[0][3] = m[3][0];
            out[1][0] = m[0][1]; out[1][1] = m[1][1]; out[1][2] = m[2][1]; out[1][3] = m[3][1];
            out[2][0] = m[0][2]; out[2][1] = m[1][2]; out[2][2] = m[2][2]; out[2][3] = m[3][2];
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
            glm::vec3 wMin(1e30f), wMax(-1e30f);
            for (const glm::vec3 &c : corners)
            {
                const glm::vec3 wc = glm::vec3(m * glm::vec4(c, 1.0f));
                wMin = glm::min(wMin, wc);
                wMax = glm::max(wMax, wc);
            }
            return AABB::FromMinMax(wMin, wMax);
        }

        void BarrierASBuffer(
            const nri::CoreInterface &nri,
            nri::CommandBuffer *cmd,
            nri::Buffer *buf,
            nri::AccessBits beforeAccess,
            nri::StageBits beforeStages,
            nri::AccessBits afterAccess,
            nri::StageBits afterStages)
        {
            if (!cmd || !buf)
                return;
            nri::BufferBarrierDesc b{};
            b.buffer = buf;
            b.before = { beforeAccess, beforeStages };
            b.after = { afterAccess, afterStages };
            nri::BarrierDesc bd{};
            bd.buffers = &b;
            bd.bufferNum = 1;
            nri.CmdBarrier(*cmd, bd);
        }
    }

    SCGISceneAccel::~SCGISceneAccel()
    {
        Shutdown();
    }

    void SCGISceneAccel::Initialize()
    {
        if (m_Initialized)
            return;

        auto *dm = DeviceManager::GetInstance();
        m_RayQueryCapable = (dm && dm->GetDevice() && dm->IsRayQuerySupported() && dm->HasRayTracingInterface());
        const nri::BufferUsageBits asInputFlag = m_RayQueryCapable
            ? nri::BufferUsageBits::ACCELERATION_STRUCTURE_BUILD_INPUT
            : nri::BufferUsageBits::NONE;

        EnsurePoolBuffer(m_VertexPool, 524288ull * sizeof(SCGIVertex), sizeof(SCGIVertex), asInputFlag, "[SCGI Vertices]");
        EnsurePoolBuffer(m_IndexPool, 1572864ull * sizeof(uint32_t), sizeof(uint32_t), asInputFlag, "[SCGI Indices]");
        EnsurePoolBuffer(m_BLASNodePool, 524288ull * sizeof(SCGIBVHNode), sizeof(SCGIBVHNode), nri::BufferUsageBits::NONE, "[SCGI BLAS Nodes]");
        EnsurePoolBuffer(m_BLASTriPool, 524288ull * sizeof(uint32_t), sizeof(uint32_t), nri::BufferUsageBits::NONE, "[SCGI BLAS Tris]");

        m_Initialized = true;
    }

    void SCGISceneAccel::DestroyPoolBuffer(PoolBuffer &pb)
    {
        auto *dm = DeviceManager::GetInstance();
        if (dm && dm->GetDevice())
        {
            const auto &nri = dm->GetCoreInterface();
            if (pb.mapped && pb.buffer) nri.UnmapBuffer(*pb.buffer);
            if (pb.srv) nri.DestroyDescriptor(pb.srv);
            if (pb.buffer) nri.DestroyBuffer(pb.buffer);
        }
        pb = {};
    }

    void SCGISceneAccel::DestroyTLAS()
    {
        auto *dm = DeviceManager::GetInstance();
        if (dm && dm->GetDevice())
        {
            const auto &nri = dm->GetCoreInterface();
            if (m_TLASDescriptor)
            {
                nri.DestroyDescriptor(m_TLASDescriptor);
                m_TLASDescriptor = nullptr;
            }
            if (m_TLAS && dm->HasRayTracingInterface())
            {
                dm->GetRayTracingInterface().DestroyAccelerationStructure(m_TLAS);
                m_TLAS = nullptr;
            }
        }
        m_TLASCapacity = 0u;
        m_TLASHasBeenBuilt = false;
    }

    void SCGISceneAccel::ClearMeshCache()
    {
        auto *dm = DeviceManager::GetInstance();
        if (dm && dm->GetDevice())
        {
            GPUUploadSync::DeviceWaitIdle(dm->GetDevice());
            BindingCache::Clear();
            if (dm->HasRayTracingInterface())
            {
                const auto &rt = dm->GetRayTracingInterface();
                for (auto &[_, sub] : m_SubmeshCache)
                {
                    if (sub.blas)
                    {
                        rt.DestroyAccelerationStructure(sub.blas);
                        sub.blas = nullptr;
                    }
                }
            }
        }
        m_SubmeshCache.clear();
        m_PendingBLASBuilds.clear();
        m_VertexPool.elementCount = 0u;
        m_IndexPool.elementCount = 0u;
        m_BLASNodePool.elementCount = 0u;
        m_BLASTriPool.elementCount = 0u;
        m_TLASHasBeenBuilt = false;
    }

    void SCGISceneAccel::Shutdown()
    {
        auto *dm = DeviceManager::GetInstance();
        if (dm && dm->GetDevice())
        {
            GPUUploadSync::DeviceWaitIdle(dm->GetDevice());
            BindingCache::Clear();
        }

        ClearMeshCache();
        DestroyTLAS();
        m_HLBVH.Shutdown();

        if (dm && dm->GetDevice() && m_ScratchBuffer)
        {
            dm->GetCoreInterface().DestroyBuffer(m_ScratchBuffer);
            m_ScratchBuffer = nullptr;
            m_ScratchCapacity = 0u;
        }

        DestroyPoolBuffer(m_VertexPool);
        DestroyPoolBuffer(m_IndexPool);
        DestroyPoolBuffer(m_BLASNodePool);
        DestroyPoolBuffer(m_BLASTriPool);

        for (auto &fs : m_FrameSets)
        {
            DestroyPoolBuffer(fs.instances);
            DestroyPoolBuffer(fs.instanceAABBs);
            DestroyPoolBuffer(fs.emissiveTris);
            DestroyPoolBuffer(fs.tlasInstances);
        }

        m_Instances.clear();
        m_InstanceAABBs.clear();
        m_EmissiveTris.clear();
        m_TLASInstances.clear();
        m_TerrainDesc = {};
        m_Initialized = false;
    }

    bool SCGISceneAccel::EnsurePoolBuffer(
        PoolBuffer &pb,
        uint64_t requiredBytes,
        uint32_t stride,
        nri::BufferUsageBits extraUsage,
        const char *debugName,
        bool preserveExisting)
    {
        const uint64_t safeReq = std::max<uint64_t>(requiredBytes, std::max<uint64_t>(stride, 16u));
        if (pb.buffer && pb.srv && pb.mapped && pb.byteCapacity >= safeReq)
            return true;

        auto *dm = DeviceManager::GetInstance();
        if (!dm || !dm->GetDevice())
            return false;

        std::vector<uint8_t> backup;
        if (preserveExisting && pb.mapped && pb.elementCount > 0u)
        {
            const uint64_t copyBytes = std::min<uint64_t>(pb.byteCapacity, static_cast<uint64_t>(pb.elementCount) * stride);
            backup.resize(copyBytes);
            std::memcpy(backup.data(), pb.mapped, copyBytes);
        }

        const uint32_t savedCount = pb.elementCount;
        const uint64_t newCap = std::max<uint64_t>(safeReq, pb.byteCapacity > 0u ? pb.byteCapacity * 2u : safeReq);

        if (pb.buffer)
        {
            GPUUploadSync::DeviceWaitIdle(dm->GetDevice());
            BindingCache::Clear();
            DestroyPoolBuffer(pb);
        }

        const auto &nri = dm->GetCoreInterface();
        nri::Device *device = dm->GetDevice();

        nri::BufferDesc bd{};
        bd.size = newCap;
        bd.structureStride = stride;
        bd.usage = nri::BufferUsageBits::SHADER_RESOURCE | extraUsage;
        if (nri.CreateCommittedBuffer(*device, nri::MemoryLocation::HOST_UPLOAD, 1.0f, bd, pb.buffer) != nri::Result::SUCCESS || !pb.buffer)
        {
            pb.buffer = nullptr;
            return false;
        }
        nri.SetDebugName(reinterpret_cast<nri::Object *>(pb.buffer), debugName);

        nri::BufferViewDesc vd{};
        vd.buffer = pb.buffer;
        vd.type = nri::BufferView::STRUCTURED_BUFFER;
        vd.offset = 0;
        vd.size = newCap;
        vd.structureStride = stride;
        if (nri.CreateBufferView(vd, pb.srv) != nri::Result::SUCCESS || !pb.srv)
        {
            DestroyPoolBuffer(pb);
            return false;
        }

        pb.mapped = static_cast<uint8_t *>(nri.MapBuffer(*pb.buffer, 0, newCap));
        pb.byteCapacity = newCap;
        if (!backup.empty() && pb.mapped)
        {
            std::memcpy(pb.mapped, backup.data(), backup.size());
            pb.elementCount = savedCount;
        }
        return pb.mapped != nullptr;
    }

    bool SCGISceneAccel::EnsureScratchBuffer(uint64_t requiredBytes)
    {
        const uint64_t aligned = std::max<uint64_t>((requiredBytes + 255ull) & ~255ull, 4ull * 1024ull * 1024ull);
        if (m_ScratchBuffer && m_ScratchCapacity >= aligned)
            return true;

        auto *dm = DeviceManager::GetInstance();
        if (!dm || !dm->GetDevice())
            return false;
        const auto &nri = dm->GetCoreInterface();

        if (m_ScratchBuffer)
        {
            GPUUploadSync::DeviceWaitIdle(dm->GetDevice());
            nri.DestroyBuffer(m_ScratchBuffer);
            m_ScratchBuffer = nullptr;
        }

        nri::BufferDesc bd{};
        bd.size = aligned;
        bd.usage = nri::BufferUsageBits::SCRATCH;
        if (nri.CreateCommittedBuffer(*dm->GetDevice(), nri::MemoryLocation::DEVICE, 1.0f, bd, m_ScratchBuffer) != nri::Result::SUCCESS)
        {
            m_ScratchBuffer = nullptr;
            m_ScratchCapacity = 0u;
            return false;
        }
        nri.SetDebugName(reinterpret_cast<nri::Object *>(m_ScratchBuffer), "[SCGI AS Scratch]");
        m_ScratchCapacity = aligned;
        return true;
    }

    bool SCGISceneAccel::EnsureTLAS(uint32_t instanceCapacity)
    {
        if (!m_RayQueryCapable)
            return false;
        const uint32_t needed = std::max(instanceCapacity, 64u);
        if (m_TLAS && m_TLASDescriptor && m_TLASCapacity >= needed)
            return true;

        auto *dm = DeviceManager::GetInstance();
        if (!dm || !dm->GetDevice() || !dm->HasRayTracingInterface())
            return false;

        GPUUploadSync::DeviceWaitIdle(dm->GetDevice());
        BindingCache::Clear();
        DestroyTLAS();

        const auto &rt = dm->GetRayTracingInterface();
        const uint32_t cap = std::min(std::max(needed, 256u), kSCGIMaxPatchInstances);

        nri::AccelerationStructureDesc asDesc{};
        asDesc.type = nri::AccelerationStructureType::TOP_LEVEL;
        asDesc.flags = nri::AccelerationStructureBits::PREFER_FAST_TRACE | nri::AccelerationStructureBits::ALLOW_UPDATE;
        asDesc.geometryOrInstanceNum = cap;

        if (rt.CreateCommittedAccelerationStructure(*dm->GetDevice(), nri::MemoryLocation::DEVICE, 1.0f, asDesc, m_TLAS) != nri::Result::SUCCESS || !m_TLAS)
        {
            m_TLAS = nullptr;
            m_RayQueryCapable = false;
            LOG_WARN("[SCGI] Failed to create TLAS; falling back to Compute HLBVH");
            return false;
        }
        if (rt.CreateAccelerationStructureDescriptor(*m_TLAS, m_TLASDescriptor) != nri::Result::SUCCESS || !m_TLASDescriptor)
        {
            DestroyTLAS();
            m_RayQueryCapable = false;
            return false;
        }

        m_TLASCapacity = cap;
        m_TLASHasBeenBuilt = false;
        return true;
    }

    SCGISceneAccel::CachedSubmesh *SCGISceneAccel::GetOrUploadSubmesh(
        const StaticMesh *mesh,
        uint32_t submeshIndex,
        uint32_t lodIndex,
        bool &outPoolReset)
    {
        outPoolReset = false;
        if (!mesh)
            return nullptr;
        const auto &meshInsts = mesh->GetMeshInstances();
        if (submeshIndex >= meshInsts.size() || !meshInsts[submeshIndex])
            return nullptr;
        const auto &prim = meshInsts[submeshIndex]->GetPrimitive();
        if (!prim || prim->vertices.empty())
            return nullptr;

        uint32_t chosenLod = 0u;
        if (lodIndex > 0u && !prim->lods.empty())
        {
            const auto &cand = prim->GetLODIndices(lodIndex);
            if (cand.size() >= 36u)
                chosenLod = lodIndex;
        }
        const auto &srcIndices = prim->GetLODIndices(chosenLod);
        if (srcIndices.size() < 3u)
            return nullptr;

        SubmeshCacheKey key{ mesh, submeshIndex, chosenLod };
        if (auto it = m_SubmeshCache.find(key); it != m_SubmeshCache.end())
            return &it->second;

        // Convert vertices into compact SCGIVertex & build CPU Binned-SAH BLAS
        CachedSubmesh entry{};
        entry.cpuVerts.resize(prim->vertices.size());
        for (size_t i = 0; i < prim->vertices.size(); ++i)
        {
            const auto &v = prim->vertices[i];
            entry.cpuVerts[i].pos = v.position;
            entry.cpuVerts[i].u = v.uv.x;
            entry.cpuVerts[i].normal = v.normal;
            entry.cpuVerts[i].v = v.uv.y;
        }
        entry.cpuIndices = srcIndices;

        std::vector<SCGIBVHNode> blasNodes;
        std::vector<uint32_t> blasTris;
        SCGIHLBVH::BuildMeshBLAS(entry.cpuVerts, entry.cpuIndices, blasNodes, blasTris);

        const uint64_t needVertBytes = static_cast<uint64_t>(m_VertexPool.elementCount + entry.cpuVerts.size()) * sizeof(SCGIVertex);
        const uint64_t needIdxBytes = static_cast<uint64_t>(m_IndexPool.elementCount + entry.cpuIndices.size()) * sizeof(uint32_t);
        const uint64_t needNodeBytes = static_cast<uint64_t>(m_BLASNodePool.elementCount + blasNodes.size()) * sizeof(SCGIBVHNode);
        const uint64_t needTriBytes = static_cast<uint64_t>(m_BLASTriPool.elementCount + blasTris.size()) * sizeof(uint32_t);

        const bool vertWillRealloc = (needVertBytes > m_VertexPool.byteCapacity);
        const bool idxWillRealloc = (needIdxBytes > m_IndexPool.byteCapacity);
        if (m_RayQueryCapable && (vertWillRealloc || idxWillRealloc))
        {
            // Existing BLASes reference old pool offsets/VkBuffers; rebuild cleanly on pool growth.
            ClearMeshCache();
            outPoolReset = true;
        }

        const nri::BufferUsageBits asInputFlag = m_RayQueryCapable
            ? nri::BufferUsageBits::ACCELERATION_STRUCTURE_BUILD_INPUT
            : nri::BufferUsageBits::NONE;

        const bool preserveExisting = !outPoolReset;
        if (!EnsurePoolBuffer(m_VertexPool, needVertBytes,
                sizeof(SCGIVertex), asInputFlag, "[SCGI Vertices]", preserveExisting)
            || !EnsurePoolBuffer(m_IndexPool, needIdxBytes,
                sizeof(uint32_t), asInputFlag, "[SCGI Indices]", preserveExisting)
            || !EnsurePoolBuffer(m_BLASNodePool, needNodeBytes,
                sizeof(SCGIBVHNode), nri::BufferUsageBits::NONE, "[SCGI BLAS Nodes]", preserveExisting)
            || !EnsurePoolBuffer(m_BLASTriPool, needTriBytes,
                sizeof(uint32_t), nri::BufferUsageBits::NONE, "[SCGI BLAS Tris]", preserveExisting))
        {
            return nullptr;
        }

        entry.vertexOffset = m_VertexPool.elementCount;
        entry.vertexCount = static_cast<uint32_t>(entry.cpuVerts.size());
        entry.indexOffset = m_IndexPool.elementCount;
        entry.indexCount = static_cast<uint32_t>(entry.cpuIndices.size());
        entry.blasNodeOffset = m_BLASNodePool.elementCount;
        entry.blasTriOffset = m_BLASTriPool.elementCount;

        std::memcpy(m_VertexPool.mapped + static_cast<size_t>(entry.vertexOffset) * sizeof(SCGIVertex),
            entry.cpuVerts.data(), entry.cpuVerts.size() * sizeof(SCGIVertex));
        m_VertexPool.elementCount += entry.vertexCount;

        std::memcpy(m_IndexPool.mapped + static_cast<size_t>(entry.indexOffset) * sizeof(uint32_t),
            entry.cpuIndices.data(), entry.cpuIndices.size() * sizeof(uint32_t));
        m_IndexPool.elementCount += entry.indexCount;

        if (!blasNodes.empty())
        {
            std::memcpy(m_BLASNodePool.mapped + static_cast<size_t>(entry.blasNodeOffset) * sizeof(SCGIBVHNode),
                blasNodes.data(), blasNodes.size() * sizeof(SCGIBVHNode));
            m_BLASNodePool.elementCount += static_cast<uint32_t>(blasNodes.size());
        }
        if (!blasTris.empty())
        {
            std::memcpy(m_BLASTriPool.mapped + static_cast<size_t>(entry.blasTriOffset) * sizeof(uint32_t),
                blasTris.data(), blasTris.size() * sizeof(uint32_t));
            m_BLASTriPool.elementCount += static_cast<uint32_t>(blasTris.size());
        }

        if (m_RayQueryCapable)
        {
            auto *dm = DeviceManager::GetInstance();
            const auto &rt = dm->GetRayTracingInterface();

            nri::BottomLevelGeometryDesc geom{};
            geom.type = nri::BottomLevelGeometryType::TRIANGLES;
            geom.flags = nri::BottomLevelGeometryBits::NONE;
            geom.triangles.vertexBuffer = m_VertexPool.buffer;
            geom.triangles.vertexOffset = static_cast<uint64_t>(entry.vertexOffset) * sizeof(SCGIVertex);
            geom.triangles.vertexNum = entry.vertexCount;
            geom.triangles.vertexStride = sizeof(SCGIVertex);
            geom.triangles.vertexFormat = nri::Format::RGB32_SFLOAT;
            geom.triangles.indexBuffer = m_IndexPool.buffer;
            geom.triangles.indexOffset = static_cast<uint64_t>(entry.indexOffset) * sizeof(uint32_t);
            geom.triangles.indexNum = entry.indexCount;
            geom.triangles.indexType = nri::IndexType::UINT32;

            nri::AccelerationStructureDesc asDesc{};
            asDesc.type = nri::AccelerationStructureType::BOTTOM_LEVEL;
            asDesc.flags = nri::AccelerationStructureBits::PREFER_FAST_TRACE;
            asDesc.geometries = &geom;
            asDesc.geometryOrInstanceNum = 1u;

            if (rt.CreateCommittedAccelerationStructure(*dm->GetDevice(), nri::MemoryLocation::DEVICE, 1.0f, asDesc, entry.blas) == nri::Result::SUCCESS && entry.blas)
            {
                entry.blasHandle = rt.GetAccelerationStructureHandle(*entry.blas);
                m_PendingBLASBuilds.push_back(key);
            }
            else
            {
                entry.blas = nullptr;
            }
        }

        auto [insIt, _] = m_SubmeshCache.emplace(key, std::move(entry));
        return &insIt->second;
    }

    void SCGISceneAccel::Update(
        nri::CommandBuffer *cmd,
        Scene *scene,
        AssetManager *assetManager,
        const glm::vec3 &cameraPos,
        bool wantRayQuery,
        bool wantHLBVH,
        uint32_t frameSlot)
    {
        IGN_PROFILE_FUNCTION();
        (void)cameraPos;

        if (!m_Initialized)
            Initialize();

        m_Instances.clear();
        m_InstanceAABBs.clear();
        m_EmissiveTris.clear();
        m_TLASInstances.clear();
        m_EmissiveTotalPower = 0.0f;
        m_TerrainDesc = {};

        glm::vec3 sceneMin(1e30f), sceneMax(-1e30f);

        if (scene && scene->registry)
        {
            for (int attempt = 0; attempt < 4; ++attempt)
            {
                bool needsRetry = false;
                auto view = scene->registry->view<TransformComponent, RenderingComponent, StaticMeshComponent>();
                for (entt::entity e : view)
                {
                    if (m_Instances.size() >= kSCGIMaxPatchInstances)
                        break;

                    const auto &[tr, rc, smc] = view.get<TransformComponent, RenderingComponent, StaticMeshComponent>(e);
                    if (!rc.visible || !rc.contributeGI || smc.handle == AssetHandle(0))
                        continue;

                    Ref<StaticMesh> mesh;
                    if (Renderer::IsDefaultMeshHandle(smc.handle))
                        mesh = Renderer::GetDefaultMeshByHandle(smc.handle);
                    else if (assetManager)
                        mesh = assetManager->GetAsset<StaticMesh>(smc.handle);
                    if (!mesh)
                        continue;

                    const glm::mat4 entityWorld = tr.world.GetMatrix();
                    const auto &submeshes = mesh->GetMeshInstances();
                    for (uint32_t sIdx = 0u; sIdx < static_cast<uint32_t>(submeshes.size()); ++sIdx)
                    {
                        if (m_Instances.size() >= kSCGIMaxPatchInstances)
                            break;
                        const auto &sub = submeshes[sIdx];
                        if (!sub || !sub->GetPrimitive())
                            continue;

                        bool poolReset = false;
                        CachedSubmesh *cached = GetOrUploadSubmesh(mesh.get(), sIdx, 0u, poolReset);
                        if (!cached)
                            continue;
                        if (poolReset)
                        {
                            // Pool grew and cleared earlier cache entries; retry immediately on this frame.
                            m_Instances.clear();
                            m_InstanceAABBs.clear();
                            m_EmissiveTris.clear();
                            m_TLASInstances.clear();
                            sceneMin = glm::vec3(1e30f);
                            sceneMax = glm::vec3(-1e30f);
                            needsRetry = true;
                            break;
                        }

                        const glm::mat4 worldMat = entityWorld * sub->global;
                        const float det = glm::determinant(glm::mat3(worldMat));
                        if (std::abs(det) <= 1e-8f || !std::isfinite(det))
                            continue;
                        const glm::mat4 invWorldMat = glm::inverse(worldMat);

                        AssetHandle matHandle = smc.ResolveMaterialHandle(sIdx, sub->GetMaterialAssetHandle());
                        Ref<Material> mat = (matHandle != AssetHandle(0) && assetManager) ? assetManager->GetAsset<Material>(matHandle) : nullptr;
                        if (!mat)
                            mat = Renderer::GetDefaultMaterial();

                        SCGIMeshInstanceGPU gpuInst{};
                        gpuInst.worldMatrix = worldMat;
                        gpuInst.invWorldMatrix = invWorldMat;
                        gpuInst.vertexOffset = cached->vertexOffset;
                        gpuInst.indexOffset = cached->indexOffset;
                        gpuInst.blasNodeOffset = cached->blasNodeOffset;
                        gpuInst.blasTriOffset = cached->blasTriOffset;
                        gpuInst.entityId = static_cast<uint32_t>(e);

                        bool isEmissive = false;
                        glm::vec3 emRad(0.0f);
                        if (mat)
                        {
                            const auto &g = mat->gpuData;
                            const bool isMasked = (mat->GetType() == MaterialType::Masked);
                            const float rawCutoff = (g.alphaCutoff > 0.0f) ? g.alphaCutoff : 0.5f;
                            const float effCutoff = std::clamp(rawCutoff / std::max(g.baseColorFactor.a, 1e-4f), 0.01f, 0.999f);
                            gpuInst.baseColorFactor = glm::vec4(
                                glm::clamp(glm::vec3(g.baseColorFactor) * g.baseWeight, glm::vec3(0.0f), glm::vec3(1.0f)),
                                isMasked ? effCutoff : g.baseColorFactor.a);
                            const float lum = (g.emissiveFactor.a > 0.0f && g.emissionLuminance > 0.0f)
                                ? (g.emissiveFactor.a * g.emissionLuminance) : 0.0f;
                            emRad = glm::max(glm::vec3(g.emissiveFactor), glm::vec3(0.0f)) * lum;
                            gpuInst.emissiveAndLum = glm::vec4(glm::vec3(g.emissiveFactor), lum);
                            isEmissive = (emRad.r + emRad.g + emRad.b) > 0.02f;

                            if (mat->baseColorTextureHandle != AssetHandle(0) && assetManager)
                            {
                                if (Ref<Texture> tex = assetManager->GetAsset<Texture>(mat->baseColorTextureHandle))
                                {
                                    const uint32_t idx = tex->GetBindlessIndex();
                                    gpuInst.albedoTexIndex = (idx != kSCGIInvalidIndex) ? static_cast<int32_t>(idx) : -1;
                                }
                            }
                            if (mat->emissiveTextureHandle != AssetHandle(0) && assetManager)
                            {
                                if (Ref<Texture> tex = assetManager->GetAsset<Texture>(mat->emissiveTextureHandle))
                                {
                                    const uint32_t idx = tex->GetBindlessIndex();
                                    gpuInst.emissiveTexIndex = (idx != kSCGIInvalidIndex) ? static_cast<int32_t>(idx) : -1;
                                }
                            }
                            if (mat->GetCullMode() == nri::CullMode::NONE)
                                gpuInst.materialFlags |= kSCGIMatFlagDoubleSided;
                            if (mat->GetType() == MaterialType::Masked)
                                gpuInst.materialFlags |= kSCGIMatFlagAlphaCutout;
                            if (isEmissive)
                                gpuInst.materialFlags |= kSCGIMatFlagEmissive;
                        }

                        const uint32_t instIdx = static_cast<uint32_t>(m_Instances.size());
                        m_Instances.push_back(gpuInst);

                        const AABB localBox = IsAABBValid(sub->localAABB) ? sub->localAABB : mesh->localAABB;
                        const AABB worldBox = TransformLocalAABB(localBox, worldMat);
                        SCGIInstanceAABB iaabb{};
                        iaabb.boundsMin = worldBox.min;
                        iaabb.boundsMax = worldBox.max;
                        iaabb.instanceIndex = instIdx;
                        m_InstanceAABBs.push_back(iaabb);
                        sceneMin = glm::min(sceneMin, worldBox.min);
                        sceneMax = glm::max(sceneMax, worldBox.max);

                        if (m_RayQueryCapable && cached->blas && cached->blasHandle != 0u)
                        {
                            nri::TopLevelInstance tli{};
                            Mat4ToRowMajor3x4(worldMat, tli.transform);
                            tli.instanceId = instIdx & 0xFFFFFFu;
                            tli.mask = 0xFFu;
                            tli.shaderBindingTableRecordOffset = 0u;
                            if ((gpuInst.materialFlags & kSCGIMatFlagAlphaCutout) != 0u)
                            {
                                tli.flags = nri::TopLevelInstanceBits::FORCE_NON_OPAQUE | nri::TopLevelInstanceBits::TRIANGLE_CULL_DISABLE;
                            }
                            else if ((gpuInst.materialFlags & kSCGIMatFlagDoubleSided) != 0u)
                            {
                                tli.flags = nri::TopLevelInstanceBits::FORCE_OPAQUE | nri::TopLevelInstanceBits::TRIANGLE_CULL_DISABLE;
                            }
                            else
                            {
                                tli.flags = nri::TopLevelInstanceBits::FORCE_OPAQUE;
                            }
                            tli.accelerationStructureHandle = cached->blasHandle;
                            m_TLASInstances.push_back(tli);
                        }

                        if (isEmissive && gpuInst.emissiveTexIndex < 0 && m_EmissiveTris.size() < kSCGIMaxEmissiveTris)
                        {
                            const uint32_t triCount = static_cast<uint32_t>(cached->cpuIndices.size() / 3u);
                            for (uint32_t t = 0u; t < triCount && m_EmissiveTris.size() < kSCGIMaxEmissiveTris; ++t)
                            {
                                const glm::vec3 p0 = glm::vec3(worldMat * glm::vec4(cached->cpuVerts[cached->cpuIndices[t * 3u + 0u]].pos, 1.0f));
                                const glm::vec3 p1 = glm::vec3(worldMat * glm::vec4(cached->cpuVerts[cached->cpuIndices[t * 3u + 1u]].pos, 1.0f));
                                const glm::vec3 p2 = glm::vec3(worldMat * glm::vec4(cached->cpuVerts[cached->cpuIndices[t * 3u + 2u]].pos, 1.0f));
                                const float area = 0.5f * glm::length(glm::cross(p1 - p0, p2 - p0));
                                if (area <= 1e-6f)
                                    continue;
                                SCGIEmissiveTriGPU et{};
                                et.v0 = p0; et.area = area;
                                et.v1 = p1; et.cdf = 0.0f;
                                et.v2 = p2; et.pdf = 0.0f;
                                et.radiance = emRad;
                                et.instanceIndex = instIdx;
                                m_EmissiveTris.push_back(et);
                            }
                        }
                    }

                    if (needsRetry)
                        break;
                }

                if (!needsRetry)
                    break;
            }

            // Terrain heightfield descriptor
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
                    ? tc.heightmapTexture->GetBindlessIndex() : kSCGIInvalidIndex;
                m_TerrainDesc.splat0TexIndex = (tc.splatTexture0 && tc.splatTexture0->GetBindlessIndex() != kSCGIInvalidIndex)
                    ? tc.splatTexture0->GetBindlessIndex() : kSCGIInvalidIndex;
                m_TerrainDesc.splat1TexIndex = (tc.splatTexture1 && tc.splatTexture1->GetBindlessIndex() != kSCGIInvalidIndex)
                    ? tc.splatTexture1->GetBindlessIndex() : kSCGIInvalidIndex;
                m_TerrainDesc.valid = (m_TerrainDesc.heightmapTexIndex != kSCGIInvalidIndex && m_TerrainDesc.heightmapTexIndex > 0u) ? 1u : 0u;
                break;
            }
        }

        if (m_Instances.empty())
        {
            sceneMin = glm::vec3(-1.0f);
            sceneMax = glm::vec3(1.0f);
        }

        m_EmissiveTotalPower = SCGIHLBVH::BuildEmissiveCDF(m_EmissiveTris);

        if (BindlessSystem::HasPendingWrites())
        {
            BindlessSystem::FlushPendingWrites();
        }

        FrameBufferSet &fs = m_FrameSets[frameSlot % kFramesInFlight];
        EnsurePoolBuffer(fs.instances, std::max<size_t>(m_Instances.size(), 1u) * sizeof(SCGIMeshInstanceGPU),
            sizeof(SCGIMeshInstanceGPU), nri::BufferUsageBits::NONE, "[SCGI PatchInstances]");
        if (!m_Instances.empty() && fs.instances.mapped)
            std::memcpy(fs.instances.mapped, m_Instances.data(), m_Instances.size() * sizeof(SCGIMeshInstanceGPU));

        EnsurePoolBuffer(fs.instanceAABBs, std::max<size_t>(m_InstanceAABBs.size(), 1u) * sizeof(SCGIInstanceAABB),
            sizeof(SCGIInstanceAABB), nri::BufferUsageBits::NONE, "[SCGI InstanceAABBs]");
        if (!m_InstanceAABBs.empty() && fs.instanceAABBs.mapped)
            std::memcpy(fs.instanceAABBs.mapped, m_InstanceAABBs.data(), m_InstanceAABBs.size() * sizeof(SCGIInstanceAABB));

        EnsurePoolBuffer(fs.emissiveTris, std::max<size_t>(m_EmissiveTris.size(), 1u) * sizeof(SCGIEmissiveTriGPU),
            sizeof(SCGIEmissiveTriGPU), nri::BufferUsageBits::NONE, "[SCGI EmissiveTris]");
        if (!m_EmissiveTris.empty() && fs.emissiveTris.mapped)
            std::memcpy(fs.emissiveTris.mapped, m_EmissiveTris.data(), m_EmissiveTris.size() * sizeof(SCGIEmissiveTriGPU));

        if (!cmd)
            return;

        auto *dm = DeviceManager::GetInstance();
        const auto &nri = dm->GetCoreInterface();

        // Hardware NRI BLAS/TLAS build (RayQuery path)
        if (wantRayQuery && m_RayQueryCapable && dm->HasRayTracingInterface())
        {
            const auto &rt = dm->GetRayTracingInterface();
            if (EnsureTLAS(static_cast<uint32_t>(m_TLASInstances.size())))
            {
                // 1. Build any newly queued BLASes
                if (!m_PendingBLASBuilds.empty())
                {
                    uint64_t maxScratch = 0u;
                    std::vector<nri::BottomLevelGeometryDesc> geoms;
                    std::vector<nri::BuildBottomLevelAccelerationStructureDesc> descs;
                    std::vector<nri::BufferBarrierDesc> postBarriers;
                    geoms.reserve(m_PendingBLASBuilds.size());
                    descs.reserve(m_PendingBLASBuilds.size());
                    postBarriers.reserve(m_PendingBLASBuilds.size());

                    for (const auto &key : m_PendingBLASBuilds)
                    {
                        auto it = m_SubmeshCache.find(key);
                        if (it == m_SubmeshCache.end() || !it->second.blas || it->second.blasBuilt)
                            continue;
                        maxScratch = std::max(maxScratch, rt.GetAccelerationStructureBuildScratchBufferSize(*it->second.blas));
                    }

                    if (EnsureScratchBuffer(maxScratch))
                    {
                        for (const auto &key : m_PendingBLASBuilds)
                        {
                            auto it = m_SubmeshCache.find(key);
                            if (it == m_SubmeshCache.end() || !it->second.blas || it->second.blasBuilt)
                                continue;
                            CachedSubmesh &sub = it->second;

                            nri::BottomLevelGeometryDesc g{};
                            g.type = nri::BottomLevelGeometryType::TRIANGLES;
                            g.flags = nri::BottomLevelGeometryBits::NONE;
                            g.triangles.vertexBuffer = m_VertexPool.buffer;
                            g.triangles.vertexOffset = static_cast<uint64_t>(sub.vertexOffset) * sizeof(SCGIVertex);
                            g.triangles.vertexNum = sub.vertexCount;
                            g.triangles.vertexStride = sizeof(SCGIVertex);
                            g.triangles.vertexFormat = nri::Format::RGB32_SFLOAT;
                            g.triangles.indexBuffer = m_IndexPool.buffer;
                            g.triangles.indexOffset = static_cast<uint64_t>(sub.indexOffset) * sizeof(uint32_t);
                            g.triangles.indexNum = sub.indexCount;
                            g.triangles.indexType = nri::IndexType::UINT32;
                            geoms.push_back(g);

                            nri::BuildBottomLevelAccelerationStructureDesc bd{};
                            bd.dst = sub.blas;
                            bd.geometries = &geoms.back();
                            bd.geometryNum = 1u;
                            bd.scratchBuffer = m_ScratchBuffer;
                            bd.scratchOffset = 0u;
                            descs.push_back(bd);

                            if (nri::Buffer *asBuf = rt.GetAccelerationStructureBuffer(*sub.blas))
                            {
                                nri::BufferBarrierDesc bb{};
                                bb.buffer = asBuf;
                                bb.before = { nri::AccessBits::ACCELERATION_STRUCTURE_WRITE, nri::StageBits::ACCELERATION_STRUCTURE };
                                bb.after = { nri::AccessBits::ACCELERATION_STRUCTURE_READ, nri::StageBits::ACCELERATION_STRUCTURE };
                                postBarriers.push_back(bb);
                            }
                            sub.blasBuilt = true;
                        }

                        // Build sequentially if reusing scratch buffer offset 0 to avoid aliasing hazards.
                        for (size_t bi = 0; bi < descs.size(); ++bi)
                        {
                            rt.CmdBuildBottomLevelAccelerationStructures(*cmd, &descs[bi], 1u);
                            nri::BufferBarrierDesc scratchB{};
                            scratchB.buffer = m_ScratchBuffer;
                            scratchB.before = { nri::AccessBits::SCRATCH_BUFFER, nri::StageBits::ACCELERATION_STRUCTURE };
                            scratchB.after = { nri::AccessBits::SCRATCH_BUFFER, nri::StageBits::ACCELERATION_STRUCTURE };
                            nri::BarrierDesc sbd{};
                            sbd.buffers = &scratchB;
                            sbd.bufferNum = 1u;
                            nri.CmdBarrier(*cmd, sbd);
                        }

                        if (!postBarriers.empty())
                        {
                            nri::BarrierDesc bd{};
                            bd.buffers = postBarriers.data();
                            bd.bufferNum = static_cast<uint32_t>(postBarriers.size());
                            nri.CmdBarrier(*cmd, bd);
                        }
                    }
                    m_PendingBLASBuilds.clear();
                }

                // 2. Upload TopLevelInstance array & rebuild TLAS
                const uint32_t tlasCount = static_cast<uint32_t>(std::min<size_t>(m_TLASInstances.size(), m_TLASCapacity));
                EnsurePoolBuffer(fs.tlasInstances, std::max<uint32_t>(tlasCount, 1u) * sizeof(nri::TopLevelInstance),
                    sizeof(nri::TopLevelInstance), nri::BufferUsageBits::ACCELERATION_STRUCTURE_BUILD_INPUT, "[SCGI TLAS Instances]");
                if (tlasCount > 0u && fs.tlasInstances.mapped)
                {
                    std::memcpy(fs.tlasInstances.mapped, m_TLASInstances.data(), tlasCount * sizeof(nri::TopLevelInstance));
                }

                const uint64_t tlasScratch = rt.GetAccelerationStructureBuildScratchBufferSize(*m_TLAS);
                if (EnsureScratchBuffer(tlasScratch) && fs.tlasInstances.buffer)
                {
                    if (m_TLASHasBeenBuilt)
                    {
                        BarrierASBuffer(nri, cmd, rt.GetAccelerationStructureBuffer(*m_TLAS),
                            nri::AccessBits::ACCELERATION_STRUCTURE_READ, nri::StageBits::COMPUTE_SHADER,
                            nri::AccessBits::ACCELERATION_STRUCTURE_WRITE, nri::StageBits::ACCELERATION_STRUCTURE);
                    }

                    nri::BuildTopLevelAccelerationStructureDesc td{};
                    td.dst = m_TLAS;
                    td.src = nullptr; // Full rebuild handles dynamic instance count cleanly on RDNA 2 (~0.1ms)
                    td.instanceNum = tlasCount;
                    td.instanceBuffer = fs.tlasInstances.buffer;
                    td.instanceOffset = 0u;
                    td.scratchBuffer = m_ScratchBuffer;
                    td.scratchOffset = 0u;
                    rt.CmdBuildTopLevelAccelerationStructures(*cmd, &td, 1u);

                    BarrierASBuffer(nri, cmd, rt.GetAccelerationStructureBuffer(*m_TLAS),
                        nri::AccessBits::ACCELERATION_STRUCTURE_WRITE, nri::StageBits::ACCELERATION_STRUCTURE,
                        nri::AccessBits::ACCELERATION_STRUCTURE_READ, nri::StageBits::COMPUTE_SHADER);
                    BarrierASBuffer(nri, cmd, m_ScratchBuffer,
                        nri::AccessBits::SCRATCH_BUFFER, nri::StageBits::ACCELERATION_STRUCTURE,
                        nri::AccessBits::SCRATCH_BUFFER, nri::StageBits::ACCELERATION_STRUCTURE);
                    m_TLASHasBeenBuilt = true;
                }
            }
        }

        // Compute HLBVH TLAS fallback build (always ready when requested or when RayQuery unavailable)
        if ((wantHLBVH || !IsRayQueryReady()) && fs.instanceAABBs.srv)
        {
            m_HLBVH.BuildTLAS(cmd, fs.instanceAABBs.srv, static_cast<uint32_t>(m_InstanceAABBs.size()), sceneMin, sceneMax);
        }
    }
}
