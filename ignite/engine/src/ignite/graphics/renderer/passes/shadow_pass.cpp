// Copyright (c) 2026 Evangelion Manuhutu

#include "ignite_pch.hpp"
#include "scene_renderer_internal.hpp"

namespace ignite
{
    void SceneRenderer::ShadowPass(nri::CommandBuffer *cmd, ICamera *camera, FrameContext *frameContext)
    {
        IGN_PROFILE_FUNCTION();

        // If no directional light has cascaded shadows enabled, write default disabled CSM buffer,
        // still render local point/spot light shadows, and return.
        if (!m_FramePacket.cascadeShadow)
        {
            const uint32_t shadowQuality = GetShadowQualityLevel();
            const uint32_t targetLocalRes = GetTargetLocalShadowResolution();
            CSM_GPUData sceneCascadeData = {};
            sceneCascadeData.cascadeIndex = -1;
            sceneCascadeData.shadowStrength = 0.0f;
            sceneCascadeData.padding = static_cast<float>(shadowQuality) + static_cast<float>(targetLocalRes) * 16.0f;
            frameContext->csmBuffer.SetData(&sceneCascadeData, sizeof(sceneCascadeData));
            if (m_CascadedShadowMap)
            {
                m_CascadedShadowMap->EnsureShaderResourceLayout(cmd, 0);
                if (frameContext && frameContext->frameIndexInFlight != 0)
                    m_CascadedShadowMap->EnsureShaderResourceLayout(cmd, frameContext->frameIndexInFlight);
            }
            LocalLightShadowPass(cmd, frameContext);
            return;
        }

        // Static
        Ref<GraphicsPipeline> staticCSMPSO = GetStaticCSMPSO();

        // Animated
        Ref<GraphicsPipeline> animatedCSMPSO = GetAnimatedCSMPSO();

        {
            int activeCascades = NUM_CASCADES;
            float effectiveShadowDist = m_FramePacket.shadowDistance;
            switch (sceneRenderSettings.shadowQuality)
            {
                case ShadowMapQuality::LOW:
                    activeCascades = 2;
                    effectiveShadowDist = std::min(m_FramePacket.shadowDistance, 80.0f);
                    break;
                case ShadowMapQuality::MEDIUM:
                    activeCascades = 3;
                    effectiveShadowDist = std::min(m_FramePacket.shadowDistance, 140.0f);
                    break;
                case ShadowMapQuality::HIGH:
                case ShadowMapQuality::ULTRA:
                case ShadowMapQuality::ULTIMATE:
                default:
                    activeCascades = NUM_CASCADES;
                    effectiveShadowDist = m_FramePacket.shadowDistance;
                    break;
            }

            // Clamp cascade splits stably by shadowQuality and m_FramePacket.shadowDistance
            // (avoid camera-view-space receiver depth clamping or far-cascade staggering that causes 1-frame flicker on camera movement).
            Ref<Texture> depthTex = m_CascadedShadowMap->GetDepthTexture(frameContext->frameIndexInFlight);
            const bool qualityOrSceneChanged = (m_CSMLastQuality != m_CascadedShadowMap->GetQuality())
                || (m_CSMLastScene != m_Scene.get())
                || (m_CSMLastCamera != camera)
                || (m_ViewsRenderedThisFrame > 1)
                || !depthTex
                || depthTex->GetCurrentLayout() == nri::Layout::UNDEFINED;
            if (qualityOrSceneChanged)
            {
                m_CSMShadowCacheValid = false;
                m_CSMCascadeInitialized.fill(false);
                m_CSMLastQuality = m_CascadedShadowMap->GetQuality();
                m_CSMLastScene = m_Scene.get();
                m_CSMLastCamera = camera;
            }

            if (depthTex && depthTex->GetCurrentLayout() == nri::Layout::UNDEFINED)
            {
                for (int inactive = activeCascades; inactive < NUM_CASCADES; ++inactive)
                {
                    if (RenderTarget *inactiveFB = m_CascadedShadowMap->GetCascadeFramebuffer(inactive, frameContext->frameIndexInFlight))
                    {
                        inactiveFB->BeginRendering(cmd, false, true);
                        inactiveFB->EndRendering(cmd);
                    }
                }
            }

            m_CascadedShadowMap->ComputeMatrices(camera, m_FramePacket.sunDirection, effectiveShadowDist, activeCascades);

            // Compute fast 64-bit state hash across cascades, camera, sun, and all shadow casters.
            // When stationary (e.g. menus, paused, inspecting a scene), reuse the already-rendered CSM depth array.
            uint64_t csmHash = 14695981039346656037ull;
            auto hashBytes = [&](const void *ptr, size_t len)
            {
                const uint8_t *b = static_cast<const uint8_t *>(ptr);
                for (size_t k = 0; k < len; ++k)
                {
                    csmHash ^= static_cast<uint64_t>(b[k]);
                    csmHash *= 1099511628211ull;
                }
            };
            hashBytes(&activeCascades, sizeof(activeCascades));
            hashBytes(&effectiveShadowDist, sizeof(effectiveShadowDist));
            hashBytes(&m_FramePacket.sunDirection, sizeof(m_FramePacket.sunDirection));
            const CSM_GPUData &computedCSM = m_CascadedShadowMap->GetGPUData();
            hashBytes(computedCSM.lightViewProj, sizeof(computedCSM.lightViewProj));
            hashBytes(&computedCSM.cascadeSplits, sizeof(computedCSM.cascadeSplits));
            for (const StaticMeshPacketItem &item : m_FramePacket.staticMeshes)
            {
                if (!item.castShadow || !item.mesh) continue;
                const void *meshPtr = item.mesh;
                const uint32_t lodCount = item.mesh->GetLODCount();
                hashBytes(&meshPtr, sizeof(meshPtr));
                hashBytes(&item.worldMatrix, sizeof(item.worldMatrix));
                hashBytes(&item.selectedLOD, sizeof(item.selectedLOD));
                hashBytes(&lodCount, sizeof(lodCount));
            }
            for (const SkeletalMeshPacketItem &item : m_FramePacket.skeletalMeshes)
            {
                if (!item.castShadow || !item.mesh) continue;
                const void *meshPtr = item.mesh;
                hashBytes(&meshPtr, sizeof(meshPtr));
                hashBytes(&item.worldMatrix, sizeof(item.worldMatrix));
                hashBytes(&item.selectedLOD, sizeof(item.selectedLOD));
                const size_t boneCount = item.component ? item.component->finalBoneTransforms.size() : 0;
                hashBytes(&boneCount, sizeof(boneCount));
                if (boneCount > 0)
                {
                    hashBytes(item.component->finalBoneTransforms.data(),
                        boneCount * sizeof(item.component->finalBoneTransforms[0]));
                }
            }
            for (const TerrainPacketItem &tItem : m_FramePacket.terrains)
            {
                if (!tItem.castShadow || !tItem.component) continue;
                const size_t chunkCount = tItem.component->chunks.size();
                hashBytes(&chunkCount, sizeof(chunkCount));
                hashBytes(&tItem.worldMatrix, sizeof(tItem.worldMatrix));
            }

            const uint32_t shadowQuality = GetShadowQualityLevel();
            const uint32_t targetLocalRes = GetTargetLocalShadowResolution();
            const float packedShadowMeta = static_cast<float>(shadowQuality) + static_cast<float>(targetLocalRes) * 16.0f;

            const bool csmCacheHit = m_CSMShadowCacheValid && csmHash == m_CSMShadowStateHash
                && depthTex && depthTex->GetCurrentLayout() == nri::Layout::SHADER_RESOURCE;
            if (csmCacheHit)
            {
                CSM_GPUData cachedSceneCascadeData = m_CascadedShadowMap->GetGPUData();
                cachedSceneCascadeData.cascadeIndex = -1;
                cachedSceneCascadeData.padding = packedShadowMeta;
                for (int i = 0; i < activeCascades; ++i)
                {
                    if (m_CSMCascadeInitialized[i])
                        cachedSceneCascadeData.lightViewProj[i] = m_CSMCachedLightViewProj[i];
                }
                frameContext->csmBuffer.SetData(&cachedSceneCascadeData, sizeof(cachedSceneCascadeData));
            }
            else
            {
                ++m_CSMUpdateCounter;

                // Share cascade data with the main scene pass (cascadeIndex is unused there).
                CSM_GPUData sceneCascadeData = m_CascadedShadowMap->GetGPUData();
                sceneCascadeData.cascadeIndex = -1;
                sceneCascadeData.padding = packedShadowMeta;

                for (int i = 0; i < activeCascades; ++i)
                {
                    // Update all cascades every frame on High/Ultra to avoid temporal lag/flicker;
                    // stagger far cascades only on Low/Medium when rendering a single camera view,
                    // and keep the previously rendered lightViewProj matrix in sync with the skipped slice.
                    uint32_t updateInterval = 1u;
                    if (m_ViewsRenderedThisFrame <= 1)
                    {
                        if (shadowQuality == 0u && i >= 1) updateInterval = 4u;
                        else if (shadowQuality == 1u && i >= 2) updateInterval = 2u;
                    }

                    if (m_CSMCascadeInitialized[i] && updateInterval > 1u &&
                        ((m_CSMUpdateCounter - m_CSMCascadeLastUpdateFrame[i]) < updateInterval))
                    {
                        sceneCascadeData.lightViewProj[i] = m_CSMCachedLightViewProj[i];
                        continue;
                    }

                    m_CSMCascadeInitialized[i] = true;
                    m_CSMCascadeLastUpdateFrame[i] = m_CSMUpdateCounter;
                    m_CSMCachedLightViewProj[i] = sceneCascadeData.lightViewProj[i];
                    IGN_PROFILE_SCOPE("Prefetch per-cascaded GPU data");

                CSM_GPUData cascadeGpuData = sceneCascadeData;
                cascadeGpuData.cascadeIndex = i;
                frameContext->csmPerCascadeBuffers[i].SetData(&cascadeGpuData, sizeof(cascadeGpuData));

                RenderTarget *csmFramebuffer = m_CascadedShadowMap->GetCascadeFramebuffer(i, frameContext->frameIndexInFlight);
                if (!csmFramebuffer)
                    break;

                bool cascadeCleared = false;
                Frustum cascadeFrustum(cascadeGpuData.lightViewProj[i]);
                const float cascadeTexelSize = m_CascadedShadowMap->GetCascadeTexelSize(i);
                // Cull casters smaller than N x N shadow texels: 2 on C1, 3 on C2, 4 on C3 (C0 keeps everything).
                const float minCasterTexels = (i >= 1) ? static_cast<float>(i + 1 > 4 ? 4 : i + 1) : 0.0f;
                const float minFarCascadeSizeSq = (minCasterTexels > 0.0f && cascadeTexelSize > 0.0f) ? (cascadeTexelSize * cascadeTexelSize * minCasterTexels * minCasterTexels) : 0.0f;
                // Far cascades don't resolve fine detail: bias the caster LOD coarser (C1 +1, C2/C3 +2).
                const uint32_t shadowLodBias = (i >= 2) ? 2u : (i == 1 ? 1u : 0u);

                // Static Mesh Shadows — batch instanced from pre-extracted FramePacket
                {
                    IGN_PROFILE_SCOPE("SceneRenderer::StaticMeshShadow::BatchCollect");

                    m_ShadowBatchBuilder.Clear();

                    const size_t staticCount = m_FramePacket.staticMeshes.size();
                    if (staticCount > 0)
                    {
                        m_FramePacket.visibilityScratch.resize(staticCount);
                        cascadeFrustum.IsAABBVisibleBatch(m_FramePacket.staticMeshAABBs.data(), staticCount, m_FramePacket.visibilityScratch.data());

                        for (size_t cIdx = 0; cIdx < staticCount; ++cIdx)
                        {
                            if (!m_FramePacket.visibilityScratch[cIdx])
                                continue;

                            const StaticMeshPacketItem &item = m_FramePacket.staticMeshes[cIdx];
                            if (!item.mesh || !item.castShadow)
                                continue;

                            const auto &instances = item.mesh->GetMeshInstances();
                            const bool testSubmesh = (item.instanceCount > 1 || minFarCascadeSizeSq > 0.0f);
                            for (size_t idx = 0; idx < instances.size() && idx < item.instanceCount; ++idx)
                            {
                                auto &meshInstance = instances[idx];
                                auto &primitive = meshInstance->GetPrimitive();
                                if (!primitive)
                                    continue;
                                if (!primitive->vertexBuffer || !primitive->indexBuffer)
                                    primitive->WriteBuffer(cmd);
                                if (!primitive->vertexBuffer || !primitive->indexBuffer)
                                    continue;

                                if (testSubmesh && (item.firstObjectIndexOffset + idx) < m_FramePacket.staticSubmeshAABBs.size())
                                {
                                    const AABB &subAABB = m_FramePacket.staticSubmeshAABBs[item.firstObjectIndexOffset + idx];
                                    if (item.instanceCount > 1 && !cascadeFrustum.IsAABBVisible(subAABB))
                                        continue;
                                    if (minFarCascadeSizeSq > 0.0f)
                                    {
                                        const glm::vec3 ext = subAABB.max - subAABB.min;
                                        if (glm::dot(ext, ext) < minFarCascadeSizeSq)
                                            continue;
                                    }
                                }

                                const uint32_t objectIndex = m_FramePacket.staticMeshObjectIndices[item.firstObjectIndexOffset + idx];
                                // Bias the caster LOD coarser on far cascades (1 texel there is 10-40 cm), clamped to the last LOD.
                                const uint32_t maxShadowLod = primitive->GetLODCount() > 0u ? primitive->GetLODCount() - 1u : 0u;
                                const uint32_t shadowLod = std::min(item.selectedLOD + shadowLodBias, maxShadowLod);
                                const Ref<IndexBuffer> lodIB = primitive->GetLODIndexBuffer(shadowLod);
                                const Ref<IndexBuffer> &activeIB = lodIB ? lodIB : primitive->indexBuffer;
                                const uint32_t lodIndexCount = activeIB->GetCount();
                                nri::Buffer *lodIBHandle = activeIB->GetHandle();

                                BatchKey key;
                                key.vertexBuffer = *primitive->vertexBuffer;
                                key.indexBuffer = lodIBHandle;
                                key.meshBindingSet = frameContext->staticMeshCSMBindingSet[i]->GetHandle();
                                key.materialBindingSet = nullptr; // CSM draws have no material binding
                                key.pipeline = staticCSMPSO ? staticCSMPSO->GetHandle() : nullptr;

                                m_ShadowBatchBuilder.Submit(key,
                                    *primitive->vertexBuffer, *activeIB,
                                    frameContext->staticMeshCSMBindingSet[i],
                                    nullptr, staticCSMPSO, lodIndexCount, objectIndex);
                            }
                        }
                    }

                    // Terrain Shadows from FramePacket
                    for (const TerrainPacketItem &tItem : m_FramePacket.terrains)
                    {
                        if (!tItem.component || !tItem.castShadow)
                            continue;

                        auto cacheIt = m_EntityObjectIndexCache.find(tItem.entity);
                        if (cacheIt == m_EntityObjectIndexCache.end() || cacheIt->second.empty())
                            continue;

                        const uint32_t objectIndex = cacheIt->second[0];
                        const uint32_t maxLod = std::min(std::max(1u, tItem.component->lodLevels), kMaxTerrainLods) - 1u;
                        const auto &chunks = tItem.component->chunks;
                        for (size_t idx = 0; idx < chunks.size(); ++idx)
                        {
                            const auto &chunk = chunks[idx];
                            if (!chunk.primitive || !chunk.primitive->vertexBuffer || !chunk.primitive->indexBuffer)
                                continue;

                            AABB worldBounds = chunk.bounds.Transform(tItem.worldMatrix);
                            if (!cascadeFrustum.IsAABBVisible(worldBounds))
                                continue;

                            const uint32_t shadowLod = std::min(chunk.activeLod + static_cast<uint32_t>(i) + 1u, maxLod);
                            const Ref<IndexBuffer> &ib = chunk.lodIndexBuffers[shadowLod] ? chunk.lodIndexBuffers[shadowLod] : chunk.primitive->indexBuffer;
                            const uint32_t idxCount = chunk.lodIndexBuffers[shadowLod] ? chunk.lodIndexCounts[shadowLod] : chunk.primitive->indexBuffer->GetCount();

                            BatchKey key;
                            key.vertexBuffer = *chunk.primitive->vertexBuffer;
                            key.indexBuffer = *ib;
                            key.meshBindingSet = frameContext->staticMeshCSMBindingSet[i]->GetHandle();
                            key.materialBindingSet = nullptr;
                            key.pipeline = staticCSMPSO ? staticCSMPSO->GetHandle() : nullptr;

                            m_ShadowBatchBuilder.Submit(key,
                                *chunk.primitive->vertexBuffer, *ib,
                                frameContext->staticMeshCSMBindingSet[i],
                                nullptr, staticCSMPSO, idxCount, objectIndex);
                        }
                    }

                    // Flush instanced shadow draws for this cascade (folds clear into first BeginRendering)
                // Open ONE dynamic rendering pass per cascade covering static, terrain, AND skeletal casters,
                // and skip per-cascade SHADER_RESOURCE transitions until all cascades complete.
                csmFramebuffer->BeginRendering(cmd, false, true);
                cascadeCleared = true;

                FlushShadowBatches(cmd, frameContext, static_cast<uint32_t>(i), false);
                }

                // Skeletal Mesh Shadows from FramePacket
                {
                    IGN_PROFILE_SCOPE("SceneRenderer::SkeletalMeshShadow");

                    const size_t skelCount = m_FramePacket.skeletalMeshes.size();
                    if (skelCount > 0)
                    {
                        m_FramePacket.visibilityScratch.resize(skelCount);
                        cascadeFrustum.IsAABBVisibleBatch(m_FramePacket.skeletalMeshAABBs.data(), skelCount, m_FramePacket.visibilityScratch.data());

                        for (size_t cIdx = 0; cIdx < skelCount; ++cIdx)
                        {
                            if (!m_FramePacket.visibilityScratch[cIdx])
                                continue;

                            const SkeletalMeshPacketItem &item = m_FramePacket.skeletalMeshes[cIdx];
                            if (!item.mesh || !item.component || !item.castShadow)
                                continue;

                            if (minFarCascadeSizeSq > 0.0f && cIdx < m_FramePacket.skeletalMeshAABBs.size())
                            {
                                const AABB &skelAABB = m_FramePacket.skeletalMeshAABBs[cIdx];
                                const glm::vec3 ext = skelAABB.max - skelAABB.min;
                                if (glm::dot(ext, ext) < minFarCascadeSizeSq)
                                    continue;
                            }

                            Ref<SkeletalMesh> skeletalMesh = ResolveAsset<SkeletalMesh>(item.component->handle);
                            if (!skeletalMesh)
                                continue;

                            const uint32_t skelLodCount = skeletalMesh->GetLODCount();
                            const uint32_t maxSkelLod = skelLodCount > 0u ? (skelLodCount - 1u) : 0u;
                            const uint32_t skelShadowLod = std::min(item.selectedLOD + shadowLodBias, maxSkelLod);

                            DrawMeshShadow(cmd, frameContext, csmFramebuffer, skeletalMesh, item.worldMatrix, item.normalMatrix, item.objectID,
                                item.component->finalBoneTransforms, item.component->cachedInstanceTransforms, animatedCSMPSO, i, item.entity, "", skelShadowLod);

                            // --- SOCKET SYSTEM: Render attached meshes for Shadows ---
                            if (skeletalMesh->GetSkeletonHandle() != AssetHandle(0))
                            {
                                Ref<Skeleton> skeleton = ResolveAsset<Skeleton>(skeletalMesh->GetSkeletonHandle());
                                if (skeleton)
                                {
                                    for (const auto &[socketName, attachedMeshHandle] : item.component->socketAttachments)
                                    {
                                        if (attachedMeshHandle == AssetHandle(0))
                                            continue;

                                        auto attachedMeshAsset = ResolveAsset<Asset>(attachedMeshHandle);
                                        if (!attachedMeshAsset)
                                            continue;

                                        glm::mat4 socketWorld = item.component->GetSocketWorldTransform(item.worldMatrix, *skeleton, socketName);
                                        glm::mat4 normalMatrix = glm::transpose(glm::inverse(glm::mat3(socketWorld)));

                                        if (attachedMeshAsset->GetAssetType() == AssetType::SkeletalMesh)
                                        {
                                            auto attachedMesh = attachedMeshAsset->As<SkeletalMesh>();
                                            DrawMeshShadow(cmd, frameContext, csmFramebuffer, attachedMesh, socketWorld, normalMatrix, item.objectID,
                                                item.component->finalBoneTransforms, std::vector<Mesh_GPUData>(), animatedCSMPSO, i, item.entity, socketName, skelShadowLod);
                                        }
                                        else if (attachedMeshAsset->GetAssetType() == AssetType::StaticMesh)
                                        {
                                            auto attachedMesh = attachedMeshAsset->As<StaticMesh>();
                                            DrawMeshShadow(cmd, frameContext, csmFramebuffer, attachedMesh, socketWorld, normalMatrix, item.objectID,
                                                std::vector<glm::mat4>(), std::vector<Mesh_GPUData>(), staticCSMPSO, i, item.entity, socketName, shadowLodBias);
                                        }
                                    }
                                }
                            }
                        }
                    }
                }

                if (csmFramebuffer->IsRendering())
                {
                    csmFramebuffer->EndRendering(cmd, false);
                }
                }

                // Upload finalized cascade matrices (including any preserved staggered cascade matrices)
                // for the main color pass after all cascade slices have been decided.
                frameContext->csmBuffer.SetData(&sceneCascadeData, sizeof(sceneCascadeData));

                m_CascadedShadowMap->EnsureShaderResourceLayout(cmd, 0);
                m_CSMShadowStateHash = csmHash;
                m_CSMShadowCacheValid = true;
            }
        }

        LocalLightShadowPass(cmd, frameContext);
    }

    void SceneRenderer::ShutdownLocalShadowResources()
    {
        m_LocalShadowStaticPSO.reset();
        m_LocalShadowAnimPSO.reset();
        m_StaticLocalShadowStaticBindingSets.clear();
        m_StaticLocalShadowAnimBindingSets.clear();
        m_DynamicLocalShadowStaticBindingSets.clear();
        m_DynamicLocalShadowAnimBindingSets.clear();

        for (auto &rt : m_StaticLocalShadowFaceRTs) rt.reset();
        m_StaticLocalShadowFaceCameraBuffers.clear();
        m_StaticLocalShadowCubeArray.reset();
        m_StaticLocalShadowDepthTex.reset();
        m_StaticLocalShadowHash = 0;
        m_StaticLocalShadowValid = false;
        m_StaticLocalShadowInitialized = false;

        for (auto &rt : m_DynamicLocalShadowFaceRTs) rt.reset();
        m_DynamicLocalShadowFaceCameraBuffers.clear();
        m_DynamicLocalShadowDirtySlices.fill(1);
        m_DynamicLocalShadowCubeArray.reset();
        m_DynamicLocalShadowDepthTex.reset();
        m_HasDynamicLocalShadows = false;
        m_DynamicLocalShadowInitialized = false;
    }

    uint32_t SceneRenderer::GetShadowQualityLevel() const
    {
        switch (sceneRenderSettings.scalability.shadows)
        {
        case ScalabilityLevel::Low:    return 0u;
        case ScalabilityLevel::Medium: return 1u;
        case ScalabilityLevel::High:   return 2u;
        case ScalabilityLevel::Ultra:  return 3u;
        default:                       return 2u;
        }
    }

    uint32_t SceneRenderer::GetTargetLocalShadowResolution() const
    {
        switch (sceneRenderSettings.scalability.shadows)
        {
        case ScalabilityLevel::Low:    return 256u;
        case ScalabilityLevel::Medium: return 512u;
        case ScalabilityLevel::High:   return 1024u;
        case ScalabilityLevel::Ultra:  return 1024u;
        default:                       return 1024u;
        }
    }

    uint32_t SceneRenderer::GetTargetMaxLocalShadowLights() const
    {
        switch (sceneRenderSettings.scalability.shadows)
        {
        case ScalabilityLevel::Low:    return 2u;
        case ScalabilityLevel::Medium: return 4u;
        case ScalabilityLevel::High:   return 8u;
        case ScalabilityLevel::Ultra:  return kMaxLocalShadowLights;
        default:                       return 8u;
        }
    }

    void SceneRenderer::EnsureLocalShadowResources()
    {
        const uint32_t targetRes = GetTargetLocalShadowResolution();
        m_ActiveMaxLocalShadowLights = GetTargetMaxLocalShadowLights();
        if (targetRes != m_LocalShadowResolution)
        {
            ShutdownLocalShadowResources();
            m_LocalShadowResolution = targetRes;
        }
        const uint32_t localRes = std::max(128u, m_LocalShadowResolution);

        auto createCubeResources = [localRes](const char *debugPrefix,
            Ref<Texture> &outCubeArray,
            Ref<Texture> &outDepthTex,
            std::array<Ref<RenderTarget>, kMaxLocalShadowLights * 6> &outFaceRTs)
        {
            if (!outCubeArray)
            {
                TextureCreateInfo cubeInfo;
                cubeInfo.width = localRes;
                cubeInfo.height = localRes;
                cubeInfo.depth = 1;
                cubeInfo.mipLevels = 1;
                cubeInfo.arraySize = kMaxLocalShadowLights * 6;
                cubeInfo.sampleCount = 1;
                cubeInfo.dimension = nri::TextureType::TEXTURE_2D;
                cubeInfo.format = nri::Format::R16_UNORM;
                cubeInfo.isCubeMap = true;
                cubeInfo.isRenderTarget = true;
                cubeInfo.isUAV = false;
                cubeInfo.bindless = true;
                cubeInfo.forceBindless = true;
                cubeInfo.samplerLinearFiltering = true;
                cubeInfo.samplerAddressU = nri::AddressMode::CLAMP_TO_EDGE;
                cubeInfo.samplerAddressV = nri::AddressMode::CLAMP_TO_EDGE;
                cubeInfo.samplerAddressW = nri::AddressMode::CLAMP_TO_EDGE;
                outCubeArray = Texture::Create(cubeInfo, std::string(debugPrefix) + " CubeArray");
            }

            if (!outDepthTex)
            {
                TextureCreateInfo depthInfo;
                depthInfo.width = localRes;
                depthInfo.height = localRes;
                depthInfo.depth = 1;
                depthInfo.mipLevels = 1;
                depthInfo.arraySize = 1;
                depthInfo.sampleCount = 1;
                depthInfo.dimension = nri::TextureType::TEXTURE_2D;
                depthInfo.format = nri::Format::D32_SFLOAT;
                depthInfo.isCubeMap = false;
                depthInfo.isRenderTarget = true;
                depthInfo.isUAV = false;
                depthInfo.bindless = false;
                outDepthTex = Texture::Create(depthInfo, std::string(debugPrefix) + " Depth");
            }

            if (!outCubeArray || !outDepthTex)
            {
                return;
            }

            for (uint32_t slice = 0; slice < kMaxLocalShadowLights * 6; ++slice)
            {
                if (!outFaceRTs[slice])
                {
                    RenderTargetCreateInfo rtInfo;
                    rtInfo.width = localRes;
                    rtInfo.height = localRes;
                    rtInfo.sampleCount = 1;
                    rtInfo.attachments = {
                        FramebufferAttachments{ "LocalShadowDist", nri::Format::R16_UNORM, nri::Layout::COLOR_ATTACHMENT, 0, slice, 1 },
                        FramebufferAttachments{ "LocalShadowDepth", nri::Format::D32_SFLOAT, nri::Layout::DEPTH_STENCIL_ATTACHMENT, 0, 0, 1 }
                    };
                    rtInfo.colorAttachmentOverrides = { outCubeArray };
                    rtInfo.depthAttachmentOverride = outDepthTex;

                    outFaceRTs[slice] = RenderTarget::Create(rtInfo, std::string(debugPrefix) + " FaceRT");
                    outFaceRTs[slice]->SetClearColorAttachmentFloat(glm::vec4(1.0f), 0);
                    outFaceRTs[slice]->SetClearDepthAttachment(1.0f, 0);
                }
            }
        };

        createCubeResources("[SceneRenderer StaticLocalShadow]",
            m_StaticLocalShadowCubeArray, m_StaticLocalShadowDepthTex, m_StaticLocalShadowFaceRTs);
        createCubeResources("[SceneRenderer DynamicLocalShadow]",
            m_DynamicLocalShadowCubeArray, m_DynamicLocalShadowDepthTex, m_DynamicLocalShadowFaceRTs);

        BindlessSystem::FlushPendingWrites();
    }

    Ref<GraphicsPipeline> SceneRenderer::GetOrCreateLocalShadowPSO(bool animated)
    {
        Ref<GraphicsPipeline> &psoRef = animated ? m_LocalShadowAnimPSO : m_LocalShadowStaticPSO;
        if (psoRef)
        {
            return psoRef;
        }

        RenderTarget *sampleRT = m_StaticLocalShadowFaceRTs[0] ? m_StaticLocalShadowFaceRTs[0].get() : m_DynamicLocalShadowFaceRTs[0].get();
        if (!sampleRT)
        {
            return nullptr;
        }

        GraphicsPipelineParams params;
        params.enableBlend = false;
        params.enableDepthTest = true;
        params.enableDepthWrite = true;
        params.enableDepthStencil = false;
        params.fillMode = nri::FillMode::SOLID;
        params.cullMode = nri::CullMode::BACK;
        params.depthFunc = nri::CompareOp::LESS_EQUAL;
        params.vertexStrideOverride = static_cast<uint32_t>(animated ? sizeof(VertexMeshAnim) : sizeof(VertexMeshStatic));

        Ref<Shader> vertexShader = Shader::Create(
            animated ? "resources/shaders/gi_point_shadow_anim.vertex.hlsl" : "resources/shaders/gi_point_shadow.vertex.hlsl",
            UMBRA_SHADER_TYPE_VERTEX, false);
        Ref<Shader> pixelShader = Shader::Create("resources/shaders/gi_point_shadow.pixel.hlsl", UMBRA_SHADER_TYPE_PIXEL, false);

        psoRef = GraphicsPipeline::Create(animated ? "SceneRenderer LocalShadow Anim PSO" : "SceneRenderer LocalShadow Static PSO");
        psoRef->SetShaders({ vertexShader, pixelShader })
            .AddBindingLayout(Renderer::GetBindingLayout(animated ? EBindingLayout::MESH_ANIM : EBindingLayout::MESH_STATIC))
            .Build(sampleRT, params);

        return psoRef;
    }

    Ref<BindingSet> SceneRenderer::GetOrCreateLocalShadowBindingSet(
        std::unordered_map<FrameContext *, std::array<Ref<BindingSet>, kMaxLocalShadowLights * 6>> &cache,
        FrameContext *frameContext, uint32_t slice, ConstantBuffer *camBuf, bool animated)
    {
        if (!frameContext || !camBuf || slice >= kMaxLocalShadowLights * 6)
        {
            return nullptr;
        }

        auto &arr = cache[frameContext];
        if (arr[slice])
        {
            return arr[slice];
        }

        nri::PipelineLayout *layout = Renderer::GetPipelineLayout(animated ? EBindingLayout::MESH_ANIM : EBindingLayout::MESH_STATIC);
        if (!layout)
        {
            return nullptr;
        }

        BindingSetDesc desc;
        desc.AddItem(BindingSetItem::PushConstants(0, sizeof(uint32_t)));
        desc.AddItem(BindingSetItem::ConstantBuffer(1, camBuf->GetDescriptor()));
        desc.AddItem(BindingSetItem::StructuredBufferSRV(2, frameContext->objectBuffer.GetDescriptor()));
        desc.AddItem(BindingSetItem::StructuredBufferSRV(3, animated ? frameContext->boneBuffer.GetDescriptor() : frameContext->instanceIndexBuffer.GetDescriptor()));
        desc.AddItem(BindingSetItem::ConstantBuffer(4, frameContext->sceneBuffer.GetDescriptor()));
        desc.AddItem(BindingSetItem::ConstantBuffer(5, frameContext->csmBuffer.GetDescriptor()));
        desc.AddItem(BindingSetItem::ConstantBuffer(6, frameContext->pointLightBuffer.GetDescriptor()));
        desc.AddItem(BindingSetItem::ConstantBuffer(7, frameContext->spotLightBuffer.GetDescriptor()));
        desc.AddItem(BindingSetItem::ConstantBuffer(8, frameContext->giBuffer.GetDescriptor()));
        desc.AddItem(BindingSetItem::StructuredBufferSRV(9, frameContext->reflectionProbeBuffer.GetDescriptor()));
        arr[slice] = BindingSet::Create(animated ? "SceneRenderer LocalShadow Anim Set0" : "SceneRenderer LocalShadow Static Set0", layout, 0, desc);
        return arr[slice];
    }

    void SceneRenderer::RenderLocalShadowPassCube(nri::CommandBuffer *cmd, FrameContext *frameContext,
        const std::vector<LocalShadowLightItem> &lights, bool staticOnly, bool includeMovableOnly,
        std::array<Ref<RenderTarget>, kMaxLocalShadowLights * 6> &faceRTs,
        std::unordered_map<FrameContext *, std::array<Ref<ConstantBuffer>, kMaxLocalShadowLights * 6>> &faceCamBufferCache,
        std::unordered_map<FrameContext *, std::array<Ref<BindingSet>, kMaxLocalShadowLights * 6>> &staticBindingCache,
        std::unordered_map<FrameContext *, std::array<Ref<BindingSet>, kMaxLocalShadowLights * 6>> &animBindingCache,
        const Ref<GraphicsPipeline> &staticPSO, const Ref<GraphicsPipeline> &animPSO)
    {
        const auto &nri = DeviceManager::GetInstance()->GetCoreInterface();
        const size_t staticCount = m_FramePacket.staticMeshes.size();
        const size_t skelCount = m_FramePacket.skeletalMeshes.size();
        auto &faceCamBuffers = faceCamBufferCache[frameContext];
        const char *camBufDebugName = staticOnly
            ? "[SceneRenderer StaticLocalShadow] Cam"
            : "[SceneRenderer DynamicLocalShadow] Cam";

        // Ensure all static shadow caster primitives have GPU VB/IB uploaded BEFORE opening any render pass
        if (staticCount > 0)
        {
            for (size_t cIdx = 0; cIdx < staticCount; ++cIdx)
            {
                const StaticMeshPacketItem &item = m_FramePacket.staticMeshes[cIdx];
                if (!item.mesh || !item.castShadow)
                    continue;
                if (staticOnly && !item.isStatic)
                    continue;
                if (includeMovableOnly && item.isStatic)
                    continue;

                const auto &instances = item.mesh->GetMeshInstances();
                for (size_t idx = 0; idx < instances.size() && idx < item.instanceCount; ++idx)
                {
                    auto &primitive = instances[idx]->GetPrimitive();
                    if (primitive && (!primitive->vertexBuffer || !primitive->indexBuffer))
                    {
                        primitive->WriteBuffer(cmd);
                    }
                }
            }
        }

        for (const LocalShadowLightItem &light : lights)
        {
            if (light.slot >= m_ActiveMaxLocalShadowLights)
            {
                continue;
            }

            const float range = std::max(light.range, 0.5f);
            const AABB lightAABB = AABB::FromMinMax(light.position - glm::vec3(range), light.position + glm::vec3(range));
            AABB spotConeAABB = lightAABB;
            if (light.isSpot)
            {
                const glm::vec3 dir = glm::dot(light.direction, light.direction) > 1e-6f
                    ? glm::normalize(light.direction)
                    : glm::vec3(0.0f, 0.0f, 1.0f);
                const float cosOuter = glm::clamp(light.cosOuterAngle, 0.0f, 0.9999f);
                const float sinOuter = std::sqrt(std::max(0.0f, 1.0f - cosOuter * cosOuter));
                const float coneRadius = (cosOuter > 1e-3f) ? (range * (sinOuter / cosOuter)) : range;
                const glm::vec3 coneTip = light.position;
                const glm::vec3 coneBase = light.position + dir * range;
                const glm::vec3 diskExt = glm::vec3(
                    std::sqrt(std::max(0.0f, 1.0f - dir.x * dir.x)),
                    std::sqrt(std::max(0.0f, 1.0f - dir.y * dir.y)),
                    std::sqrt(std::max(0.0f, 1.0f - dir.z * dir.z))) * coneRadius;
                spotConeAABB.min = glm::max(lightAABB.min, glm::min(coneTip, coneBase - diskExt));
                spotConeAABB.max = glm::min(lightAABB.max, glm::max(coneTip, coneBase + diskExt));
            }

            for (uint32_t face = 0; face < 6; ++face)
            {
                const uint32_t slice = light.slot * 6u + face;
                RenderTarget *rt = faceRTs[slice].get();
                if (!rt)
                {
                    continue;
                }

                glm::mat4 faceView(1.0f);
                glm::mat4 faceProj(1.0f);
                SceneCaptureRenderer::GetCubemapFaceViewProj(light.position, face, 0.05f, range, faceView, faceProj);
                const Frustum faceFrustum(faceProj * faceView);

                if (light.isSpot && !faceFrustum.IsAABBVisible(spotConeAABB))
                {
                    if (staticOnly)
                    {
                        rt->BeginRendering(cmd, true, true);
                        rt->EndRendering(cmd);
                    }
                    else if (m_DynamicLocalShadowDirtySlices[slice])
                    {
                        rt->BeginRendering(cmd, true, true);
                        rt->EndRendering(cmd);
                        m_DynamicLocalShadowDirtySlices[slice] = 0;
                    }
                    continue;
                }

                if (!faceCamBuffers[slice])
                {
                    faceCamBuffers[slice] = ConstantBuffer::Create(sizeof(CameraBufferData), true, 1, camBufDebugName);
                }
                ConstantBuffer *camBuf = faceCamBuffers[slice].get();
                if (!camBuf)
                {
                    continue;
                }

                CameraBufferData camData{};
                camData.viewProjection = faceProj;
                camData.view = faceView;
                camData.position = glm::vec4(light.position, std::max(light.range, 1e-4f));
                camBuf->SetData(&camData, sizeof(camData));

                rt->BeginRendering(cmd, true, true);
                if (!staticOnly)
                {
                    m_DynamicLocalShadowDirtySlices[slice] = 1;
                }

                Ref<BindingSet> staticSet = GetOrCreateLocalShadowBindingSet(staticBindingCache, frameContext, slice, camBuf, false);
                if (staticPSO && staticPSO->GetHandle() && staticSet)
                {
                    m_ShadowBatchBuilder.Clear();

                    if (staticCount > 0)
                    {
                        m_FramePacket.visibilityScratch.resize(staticCount);
                        faceFrustum.IsAABBVisibleBatch(m_FramePacket.staticMeshAABBs.data(), staticCount, m_FramePacket.visibilityScratch.data());

                        for (size_t cIdx = 0; cIdx < staticCount; ++cIdx)
                        {
                            if (!m_FramePacket.visibilityScratch[cIdx])
                                continue;

                            const StaticMeshPacketItem &item = m_FramePacket.staticMeshes[cIdx];
                            if (!item.mesh || !item.castShadow)
                                continue;
                            if (staticOnly && !item.isStatic)
                                continue;
                            if (includeMovableOnly && item.isStatic)
                                continue;

                            const auto &instances = item.mesh->GetMeshInstances();
                            for (size_t idx = 0; idx < instances.size() && idx < item.instanceCount; ++idx)
                            {
                                auto &meshInstance = instances[idx];
                                auto &primitive = meshInstance->GetPrimitive();
                                if (!primitive || !primitive->vertexBuffer || !primitive->indexBuffer)
                                    continue;

                                if (item.instanceCount > 1 && (item.firstObjectIndexOffset + idx) < m_FramePacket.staticSubmeshAABBs.size())
                                {
                                    if (!faceFrustum.IsAABBVisible(m_FramePacket.staticSubmeshAABBs[item.firstObjectIndexOffset + idx]))
                                        continue;
                                }

                                const uint32_t objectIndex = m_FramePacket.staticMeshObjectIndices[item.firstObjectIndexOffset + idx];
                                const uint32_t maxCasterLod = primitive->GetLODCount() > 0u ? (primitive->GetLODCount() - 1u) : 0u;
                                const uint32_t shadowLod = staticOnly ? 0u : std::min(item.selectedLOD, maxCasterLod);
                                const Ref<IndexBuffer> lodIB = primitive->GetLODIndexBuffer(shadowLod);
                                const Ref<IndexBuffer> &activeIB = lodIB ? lodIB : primitive->indexBuffer;
                                BatchKey key;
                                key.vertexBuffer = *primitive->vertexBuffer;
                                key.indexBuffer = *activeIB;
                                key.meshBindingSet = staticSet->GetHandle();
                                key.materialBindingSet = nullptr;
                                key.pipeline = staticPSO->GetHandle();

                                m_ShadowBatchBuilder.Submit(key,
                                    *primitive->vertexBuffer, *activeIB,
                                    staticSet, nullptr, staticPSO,
                                    activeIB->GetCount(), objectIndex);
                            }
                        }
                    }

                    for (const TerrainPacketItem &tItem : m_FramePacket.terrains)
                    {
                        if (!tItem.component || !tItem.castShadow)
                            continue;
                        if (staticOnly && !tItem.isStatic)
                            continue;
                        if (includeMovableOnly && tItem.isStatic)
                            continue;

                        auto cacheIt = m_EntityObjectIndexCache.find(tItem.entity);
                        if (cacheIt == m_EntityObjectIndexCache.end() || cacheIt->second.empty())
                            continue;

                        const uint32_t objectIndex = cacheIt->second[0];
                        const uint32_t maxLod = std::min(std::max(1u, tItem.component->lodLevels), kMaxTerrainLods) - 1u;
                        const auto &chunks = tItem.component->chunks;
                        for (size_t idx = 0; idx < chunks.size(); ++idx)
                        {
                            const auto &chunk = chunks[idx];
                            if (!chunk.primitive || !chunk.primitive->vertexBuffer || !chunk.primitive->indexBuffer)
                                continue;

                            const AABB worldBounds = chunk.bounds.Transform(tItem.worldMatrix);
                            if (!faceFrustum.IsAABBVisible(worldBounds))
                                continue;

                            const uint32_t shadowLod = std::min(chunk.activeLod + 1u, maxLod);
                            const Ref<IndexBuffer> &ib = chunk.lodIndexBuffers[shadowLod] ? chunk.lodIndexBuffers[shadowLod] : chunk.primitive->indexBuffer;
                            const uint32_t idxCount = chunk.lodIndexBuffers[shadowLod] ? chunk.lodIndexCounts[shadowLod] : chunk.primitive->indexBuffer->GetCount();

                            BatchKey key;
                            key.vertexBuffer = *chunk.primitive->vertexBuffer;
                            key.indexBuffer = *ib;
                            key.meshBindingSet = staticSet->GetHandle();
                            key.materialBindingSet = nullptr;
                            key.pipeline = staticPSO->GetHandle();

                            m_ShadowBatchBuilder.Submit(key,
                                *chunk.primitive->vertexBuffer, *ib,
                                staticSet, nullptr, staticPSO,
                                idxCount, objectIndex);
                        }
                    }

                    if (!m_ShadowBatchBuilder.IsEmpty())
                    {
                        m_ShadowBatchBuilder.Finalize();
                        const auto &batches = m_ShadowBatchBuilder.GetBatches();

                        std::vector<uint32_t> allObjectIndices;
                        std::vector<uint32_t> batchBaseOffsets;
                        batchBaseOffsets.reserve(batches.size());
                        for (const DrawBatch &batch : batches)
                        {
                            batchBaseOffsets.push_back(static_cast<uint32_t>(allObjectIndices.size()));
                            allObjectIndices.insert(allObjectIndices.end(), batch.objectIndices.begin(), batch.objectIndices.end());
                        }

                        const uint32_t globalBaseOffset = frameContext->instanceIndexAllocator.Allocate(
                            cmd, allObjectIndices.data(), static_cast<uint32_t>(allObjectIndices.size()));

                        nri.CmdSetPipelineLayout(*cmd, nri::BindPoint::GRAPHICS, *staticPSO->GetPipelineLayout());
                        nri.CmdSetPipeline(*cmd, *staticPSO->GetHandle());
                        nri::SetDescriptorSetDesc set0 = { 0, staticSet->GetHandle(), nri::BindPoint::GRAPHICS };
                        nri.CmdSetDescriptorSet(*cmd, set0);

                        for (size_t bIdx = 0; bIdx < batches.size(); ++bIdx)
                        {
                            const DrawBatch &batch = batches[bIdx];
                            if (!batch.vertexBuffer || !batch.indexBuffer)
                                continue;

                            const uint32_t baseOffset = globalBaseOffset + batchBaseOffsets[bIdx];
                            nri::VertexBufferDesc vbDesc = {};
                            vbDesc.buffer = batch.vertexBuffer;
                            vbDesc.offset = 0;
                            vbDesc.stride = batch.vertexStride ? batch.vertexStride : static_cast<uint32_t>(sizeof(VertexMeshStatic));
                            nri.CmdSetVertexBuffers(*cmd, 0, &vbDesc, 1);
                            nri.CmdSetIndexBuffer(*cmd, *batch.indexBuffer, 0, nri::IndexType::UINT32);

                            nri::SetRootConstantsDesc rootConstDesc = {};
                            rootConstDesc.rootConstantIndex = 0;
                            rootConstDesc.data = &baseOffset;
                            rootConstDesc.size = sizeof(baseOffset);
                            rootConstDesc.offset = 0;
                            rootConstDesc.bindPoint = nri::BindPoint::GRAPHICS;
                            nri.CmdSetRootConstants(*cmd, rootConstDesc);

                            nri::DrawIndexedDesc drawDesc = {};
                            drawDesc.indexNum = batch.indexCount;
                            drawDesc.instanceNum = batch.GetInstanceCount();
                            nri.CmdDrawIndexed(*cmd, drawDesc);
                            Renderer::Stats.shadowDrawCallCount++;
                        }
                    }
                }

                if (skelCount > 0 && animPSO && animPSO->GetHandle())
                {
                    Ref<BindingSet> animSet = GetOrCreateLocalShadowBindingSet(animBindingCache, frameContext, slice, camBuf, true);
                    if (animSet && animSet->GetHandle())
                    {
                        m_FramePacket.visibilityScratch.resize(skelCount);
                        faceFrustum.IsAABBVisibleBatch(m_FramePacket.skeletalMeshAABBs.data(), skelCount, m_FramePacket.visibilityScratch.data());

                        nri.CmdSetPipelineLayout(*cmd, nri::BindPoint::GRAPHICS, *animPSO->GetPipelineLayout());
                        nri.CmdSetPipeline(*cmd, *animPSO->GetHandle());
                        nri::SetDescriptorSetDesc set0 = { 0, animSet->GetHandle(), nri::BindPoint::GRAPHICS };
                        nri.CmdSetDescriptorSet(*cmd, set0);

                        for (size_t cIdx = 0; cIdx < skelCount; ++cIdx)
                        {
                            if (!m_FramePacket.visibilityScratch[cIdx])
                                continue;

                            const SkeletalMeshPacketItem &item = m_FramePacket.skeletalMeshes[cIdx];
                            if (!item.mesh || !item.component || !item.castShadow)
                                continue;
                            if (staticOnly && !item.isStatic)
                                continue;
                            if (includeMovableOnly && item.isStatic)
                                continue;

                            auto cacheIt = m_EntityObjectIndexCache.find(item.entity);
                            if (cacheIt == m_EntityObjectIndexCache.end())
                                continue;

                            const auto &instances = item.mesh->GetMeshInstances();
                            for (size_t idx = 0; idx < instances.size() && idx < cacheIt->second.size(); ++idx)
                            {
                                auto &primitive = instances[idx]->GetPrimitive();
                                if (!primitive || !primitive->vertexBuffer || !primitive->indexBuffer)
                                    continue;

                                const uint32_t maxLod = primitive->GetLODCount() > 0u ? (primitive->GetLODCount() - 1u) : 0u;
                                const uint32_t localShadowLod = std::min(item.selectedLOD + 1u, maxLod);
                                const Ref<IndexBuffer> lodIB = primitive->GetLODIndexBuffer(localShadowLod);
                                const Ref<IndexBuffer> &activeIB = lodIB ? lodIB : primitive->indexBuffer;

                                nri::VertexBufferDesc vbDesc = {};
                                vbDesc.buffer = primitive->vertexBuffer->GetHandle();
                                vbDesc.offset = 0;
                                vbDesc.stride = static_cast<uint32_t>(sizeof(VertexMeshAnim));
                                nri.CmdSetVertexBuffers(*cmd, 0, &vbDesc, 1);
                                nri.CmdSetIndexBuffer(*cmd, *activeIB->GetHandle(), 0, nri::IndexType::UINT32);

                                uint32_t objectIndex = cacheIt->second[idx];
                                nri::SetRootConstantsDesc rootConstDesc = {};
                                rootConstDesc.rootConstantIndex = 0;
                                rootConstDesc.data = &objectIndex;
                                rootConstDesc.size = sizeof(objectIndex);
                                rootConstDesc.offset = 0;
                                rootConstDesc.bindPoint = nri::BindPoint::GRAPHICS;
                                nri.CmdSetRootConstants(*cmd, rootConstDesc);

                                nri::DrawIndexedDesc drawDesc = {};
                                drawDesc.indexNum = activeIB->GetCount();
                                drawDesc.instanceNum = 1;
                                nri.CmdDrawIndexed(*cmd, drawDesc);
                                Renderer::Stats.shadowDrawCallCount++;
                            }
                        }
                    }
                }

                rt->EndRendering(cmd);
            }
        }
    }

    void SceneRenderer::LocalLightShadowPass(nri::CommandBuffer *cmd, FrameContext *frameContext)
    {
        IGN_PROFILE_FUNCTION();

        m_GIGPUData.bakePointShadowCubeArrayIndex = -1;
        m_GIGPUData.dynamicPointShadowCubeArrayIndex = -1;

        if (!cmd || !frameContext || m_FramePacket.localShadowLights.empty())
        {
            return;
        }

        EnsureLocalShadowResources();
        if (!m_StaticLocalShadowCubeArray || !m_DynamicLocalShadowCubeArray)
        {
            return;
        }

        if (!m_StaticLocalShadowInitialized)
        {
            for (auto &rt : m_StaticLocalShadowFaceRTs)
            {
                if (rt)
                {
                    rt->BeginRendering(cmd, true, true);
                    rt->EndRendering(cmd);
                }
            }
            m_StaticLocalShadowInitialized = true;
        }
        if (!m_DynamicLocalShadowInitialized)
        {
            for (auto &rt : m_DynamicLocalShadowFaceRTs)
            {
                if (rt)
                {
                    rt->BeginRendering(cmd, true, true);
                    rt->EndRendering(cmd);
                }
            }
            m_DynamicLocalShadowInitialized = true;
            m_DynamicLocalShadowDirtySlices.fill(0);
        }

        auto aabbIntersects = [](const AABB &a, const AABB &b) -> bool
        {
            return a.min.x <= b.max.x && a.max.x >= b.min.x
                && a.min.y <= b.max.y && a.max.y >= b.min.y
                && a.min.z <= b.max.z && a.max.z >= b.min.z;
        };

        auto hasMovableInLightBounds = [&](const LocalShadowLightItem &light) -> bool
        {
            const float range = std::max(light.range, 0.5f);
            const AABB lightAABB = AABB::FromMinMax(light.position - glm::vec3(range), light.position + glm::vec3(range));

            for (size_t i = 0; i < m_FramePacket.staticMeshes.size(); ++i)
            {
                const auto &item = m_FramePacket.staticMeshes[i];
                if (item.castShadow && !item.isStatic && aabbIntersects(m_FramePacket.staticMeshAABBs[i], lightAABB))
                    return true;
            }
            for (size_t i = 0; i < m_FramePacket.skeletalMeshes.size(); ++i)
            {
                const auto &item = m_FramePacket.skeletalMeshes[i];
                if (item.castShadow && !item.isStatic && aabbIntersects(m_FramePacket.skeletalMeshAABBs[i], lightAABB))
                    return true;
            }
            for (const auto &item : m_FramePacket.terrains)
            {
                if (item.castShadow && !item.isStatic)
                    return true;
            }
            return false;
        };

        std::vector<LocalShadowLightItem> staticBakedLights;
        std::vector<LocalShadowLightItem> unbakedDynamicLights;
        std::vector<LocalShadowLightItem> movableOverlayLights;
        std::vector<LocalShadowLightItem> idleBakedLights;
        staticBakedLights.reserve(m_FramePacket.localShadowLights.size());
        unbakedDynamicLights.reserve(m_FramePacket.localShadowLights.size());
        movableOverlayLights.reserve(m_FramePacket.localShadowLights.size());
        idleBakedLights.reserve(m_FramePacket.localShadowLights.size());

        for (const LocalShadowLightItem &light : m_FramePacket.localShadowLights)
        {
            if (light.bakeStaticShadow)
            {
                staticBakedLights.push_back(light);
                if (hasMovableInLightBounds(light))
                {
                    movableOverlayLights.push_back(light);
                }
                else
                {
                    idleBakedLights.push_back(light);
                }
            }
            else
            {
                unbakedDynamicLights.push_back(light);
            }
        }

        // Compute deterministic content hash for static local shadows (static casters + shadow lights)
        uint64_t staticHash = 14695981039346656037ull;
        auto mixBytes = [&staticHash](const void *data, size_t size)
        {
            const auto *bytes = static_cast<const uint8_t *>(data);
            for (size_t i = 0; i < size; ++i)
            {
                staticHash ^= bytes[i];
                staticHash *= 1099511628211ull;
            }
        };

        mixBytes(&m_LocalShadowResolution, sizeof(m_LocalShadowResolution));
        mixBytes(&m_ActiveMaxLocalShadowLights, sizeof(m_ActiveMaxLocalShadowLights));

        for (const LocalShadowLightItem &l : m_FramePacket.localShadowLights)
        {
            mixBytes(&l.slot, sizeof(l.slot));
            mixBytes(&l.position, sizeof(l.position));
            mixBytes(&l.range, sizeof(l.range));
            mixBytes(&l.isSpot, sizeof(l.isSpot));
            mixBytes(&l.bakeStaticShadow, sizeof(l.bakeStaticShadow));
            if (l.isSpot)
            {
                mixBytes(&l.direction, sizeof(l.direction));
                mixBytes(&l.cosOuterAngle, sizeof(l.cosOuterAngle));
            }
        }
        bool hasUninitializedStaticCaster = false;
        for (size_t i = 0; i < m_FramePacket.staticMeshes.size(); ++i)
        {
            const auto &item = m_FramePacket.staticMeshes[i];
            if (!item.castShadow || !item.isStatic) continue;
            mixBytes(&item.objectID, sizeof(item.objectID));
            mixBytes(&item.worldMatrix, sizeof(item.worldMatrix));
            const void *meshPtr = item.mesh;
            mixBytes(&meshPtr, sizeof(meshPtr));
            if (i < m_FramePacket.staticMeshAABBs.size())
            {
                const AABB &aabb = m_FramePacket.staticMeshAABBs[i];
                mixBytes(&aabb.min, sizeof(aabb.min));
                mixBytes(&aabb.max, sizeof(aabb.max));
                if (aabb.min.x > aabb.max.x)
                    hasUninitializedStaticCaster = true;
            }
            else
            {
                hasUninitializedStaticCaster = true;
            }
            uint32_t readyPrimitives = 0;
            if (item.mesh)
            {
                const auto &instances = item.mesh->GetMeshInstances();
                for (size_t idx = 0; idx < instances.size() && idx < item.instanceCount; ++idx)
                {
                    if (auto &prim = instances[idx]->GetPrimitive())
                    {
                        if ((prim->vertexBuffer && prim->indexBuffer) || (!prim->vertices.empty() && !prim->indices.empty()))
                            ++readyPrimitives;
                    }
                }
            }
            mixBytes(&readyPrimitives, sizeof(readyPrimitives));
        }
        for (const auto &item : m_FramePacket.terrains)
        {
            if (!item.castShadow || !item.isStatic) continue;
            mixBytes(&item.objectID, sizeof(item.objectID));
            mixBytes(&item.worldMatrix, sizeof(item.worldMatrix));
        }

        const bool needStaticRebuild = !staticBakedLights.empty() && (!m_StaticLocalShadowValid || staticHash != m_StaticLocalShadowHash);
        const bool needDynamicRender = !unbakedDynamicLights.empty() || !movableOverlayLights.empty();

        Ref<GraphicsPipeline> staticPSO = GetOrCreateLocalShadowPSO(false);
        Ref<GraphicsPipeline> animPSO = GetOrCreateLocalShadowPSO(true);

        if (needStaticRebuild)
        {
            // Clear slices belonging to non-baked lights so min(static, dynamic) never applies stale static data
            for (const LocalShadowLightItem &unbaked : unbakedDynamicLights)
            {
                if (unbaked.slot < kMaxLocalShadowLights)
                {
                    for (uint32_t face = 0; face < 6; ++face)
                    {
                        RenderTarget *rt = m_StaticLocalShadowFaceRTs[unbaked.slot * 6u + face].get();
                        if (rt)
                        {
                            rt->BeginRendering(cmd, true, true);
                            rt->EndRendering(cmd);
                        }
                    }
                }
            }

            RenderLocalShadowPassCube(cmd, frameContext, staticBakedLights, true, false,
                m_StaticLocalShadowFaceRTs, m_StaticLocalShadowFaceCameraBuffers,
                m_StaticLocalShadowStaticBindingSets, m_StaticLocalShadowAnimBindingSets,
                staticPSO, animPSO);

            if (staticPSO && staticPSO->GetHandle() && !hasUninitializedStaticCaster)
            {
                m_StaticLocalShadowHash = staticHash;
                m_StaticLocalShadowValid = true;
            }
            else
            {
                m_StaticLocalShadowValid = false;
            }
        }
        else if (staticBakedLights.empty())
        {
            m_StaticLocalShadowValid = false;
            m_StaticLocalShadowHash = 0;
        }

        if (needDynamicRender)
        {
            // Clear only previously dirty dynamic slices belonging to now-idle baked lights
            for (const LocalShadowLightItem &baked : idleBakedLights)
            {
                if (baked.slot < kMaxLocalShadowLights)
                {
                    for (uint32_t face = 0; face < 6; ++face)
                    {
                        const uint32_t slice = baked.slot * 6u + face;
                        if (!m_DynamicLocalShadowDirtySlices[slice])
                            continue;

                        RenderTarget *rt = m_DynamicLocalShadowFaceRTs[slice].get();
                        if (rt)
                        {
                            rt->BeginRendering(cmd, true, true);
                            rt->EndRendering(cmd);
                        }
                        m_DynamicLocalShadowDirtySlices[slice] = 0;
                    }
                }
            }

            if (!unbakedDynamicLights.empty())
            {
                RenderLocalShadowPassCube(cmd, frameContext, unbakedDynamicLights, false, false,
                    m_DynamicLocalShadowFaceRTs, m_DynamicLocalShadowFaceCameraBuffers,
                    m_DynamicLocalShadowStaticBindingSets, m_DynamicLocalShadowAnimBindingSets,
                    staticPSO, animPSO);
            }

            if (!movableOverlayLights.empty())
            {
                RenderLocalShadowPassCube(cmd, frameContext, movableOverlayLights, false, true,
                    m_DynamicLocalShadowFaceRTs, m_DynamicLocalShadowFaceCameraBuffers,
                    m_DynamicLocalShadowStaticBindingSets, m_DynamicLocalShadowAnimBindingSets,
                    staticPSO, animPSO);
            }

            m_HasDynamicLocalShadows = true;
        }
        else
        {
            m_HasDynamicLocalShadows = false;
        }

        if (!staticBakedLights.empty() && m_StaticLocalShadowValid && m_StaticLocalShadowCubeArray->GetBindlessIndex() != UINT32_MAX)
        {
            m_GIGPUData.bakePointShadowCubeArrayIndex = static_cast<int32_t>(m_StaticLocalShadowCubeArray->GetBindlessIndex());
        }
        if (m_HasDynamicLocalShadows && m_DynamicLocalShadowCubeArray->GetBindlessIndex() != UINT32_MAX)
        {
            m_GIGPUData.dynamicPointShadowCubeArrayIndex = static_cast<int32_t>(m_DynamicLocalShadowCubeArray->GetBindlessIndex());
        }
    }


    Ref<GraphicsPipeline> SceneRenderer::GetOrCreateCMSPSO(
        std::unordered_map<FramebufferKey, Ref<GraphicsPipeline>, FramebufferKeyHash> &cache,
        RenderTarget *framebuffer, const char *vertexShaderPath, const char *pixelShaderPath,
        EBindingLayout meshLayout)
    {
        if (!framebuffer)
            return nullptr;

        auto key = MakeFramebufferKey(framebuffer, nri::FillMode::SOLID);
        auto it = cache.find(key);
        if (it != cache.end())
        {
            return it->second;
        }

        GraphicsPipelineParams params;
        params.enableDepthWrite = true;
        params.enableDepthTest = true;
        params.enableDepthClip = false;
        params.depthFunc = nri::CompareOp::LESS;
        params.cullMode = nri::CullMode::BACK;
        params.fillMode = nri::FillMode::SOLID;
        // Shader only reads a subset of the vertex; stream stride must be the full buffer stride.
        params.vertexStrideOverride = static_cast<uint32_t>(meshLayout == EBindingLayout::MESH_ANIM ? sizeof(VertexMeshAnim) : sizeof(VertexMeshStatic));

        Ref<Shader> vertexShader = Shader::Create(vertexShaderPath, UMBRA_SHADER_TYPE_VERTEX, false);
        (void)pixelShaderPath;

        Ref<GraphicsPipeline> pipeline = GraphicsPipeline::Create("CSM Shadow Pipeline");
        pipeline->SetShaders({ vertexShader })
            .AddBindingLayout(Renderer::GetBindingLayout(meshLayout))
            .Build(framebuffer, params);

        if (pipeline)
        {
            cache.emplace(key, pipeline);
        }

        return pipeline;
    }

    // Helper to build a geometry pipeline for a framebuffer (once) and cache it.

    Ref<GraphicsPipeline> SceneRenderer::GetAnimatedCSMPSO()
    {
        RenderTarget *framebuffer = m_CascadedShadowMap->GetCascadeFramebuffer(0);
        return GetOrCreateCMSPSO(m_AnimatedCSMPSOCache, framebuffer,
            "resources/shaders/csm_anim.vertex.hlsl", "resources/shaders/csm.pixel.hlsl",
            EBindingLayout::MESH_ANIM);
    }

    Ref<GraphicsPipeline> SceneRenderer::GetStaticCSMPSO()
    {
        RenderTarget *framebuffer = m_CascadedShadowMap->GetCascadeFramebuffer(0);
        return GetOrCreateCMSPSO(m_StaticCSMPSOCache, framebuffer,
            "resources/shaders/csm_static.vertex.hlsl", "resources/shaders/csm.pixel.hlsl",
            EBindingLayout::MESH_STATIC);
    }

    // Helper to build an environment pipeline per framebuffer (once)

    bool SceneRenderer::FlushShadowBatches(nri::CommandBuffer *cmd, FrameContext *frameContext, uint32_t cascadeIndex, bool clearDepth)
    {
        if (m_ShadowBatchBuilder.IsEmpty())
            return false;

        IGN_PROFILE_SCOPE("SceneRenderer::FlushShadowBatches");

        m_ShadowBatchBuilder.Finalize();
        const auto &batches = m_ShadowBatchBuilder.GetBatches();

        // Batch upload all instance indices upfront in a single contiguous writeBuffer call
        std::vector<uint32_t> allObjectIndices;
        std::vector<uint32_t> batchBaseOffsets;
        batchBaseOffsets.reserve(batches.size());

        for (const DrawBatch &batch : batches)
        {
            const auto offset = static_cast<uint32_t>(allObjectIndices.size());
            batchBaseOffsets.push_back(offset);
            allObjectIndices.insert(allObjectIndices.end(), batch.objectIndices.begin(), batch.objectIndices.end());
        }
        if (allObjectIndices.empty())
            return false;

        const uint32_t globalBaseOffset = frameContext->instanceIndexAllocator.Allocate(
            cmd,
            allObjectIndices.data(),
            static_cast<uint32_t>(allObjectIndices.size()));

        RenderTarget *csmFramebuffer = m_CascadedShadowMap->GetCascadeFramebuffer(cascadeIndex, frameContext->frameIndexInFlight);
        if (!csmFramebuffer)
            return false;

        const bool startedRendering = !csmFramebuffer->IsRendering();
        if (startedRendering)
            csmFramebuffer->BeginRendering(cmd, false, clearDepth);

        const auto &nri = DeviceManager::GetInstance()->GetCoreInterface();
        nri::PipelineLayout *lastLayout = nullptr;
        nri::Pipeline *lastPipeline = nullptr;
        nri::DescriptorSet *lastSet0 = nullptr;
        nri::Buffer *lastVB = nullptr;
        uint32_t lastStride = 0;
        nri::Buffer *lastIB = nullptr;

        for (size_t i = 0; i < batches.size(); ++i)
        {
            const DrawBatch &batch = batches[i];
            if (!batch.meshBindingSet || !batch.vertexBuffer || !batch.indexBuffer || !batch.pipeline || !batch.pipeline->GetHandle())
                continue;

            const uint32_t baseOffset = globalBaseOffset + batchBaseOffsets[i];

            nri::PipelineLayout *layout = batch.pipeline->GetPipelineLayout();
            if (layout != lastLayout)
            {
                nri.CmdSetPipelineLayout(*cmd, nri::BindPoint::GRAPHICS, *layout);
                lastLayout = layout;
                lastSet0 = nullptr;
            }
            if (batch.pipeline->GetHandle() != lastPipeline)
            {
                nri.CmdSetPipeline(*cmd, *batch.pipeline->GetHandle());
                lastPipeline = batch.pipeline->GetHandle();
            }

            if (batch.meshBindingSet->GetHandle() != lastSet0)
            {
                nri::SetDescriptorSetDesc set0 = { 0, batch.meshBindingSet->GetHandle(), nri::BindPoint::GRAPHICS };
                nri.CmdSetDescriptorSet(*cmd, set0);
                lastSet0 = batch.meshBindingSet->GetHandle();
            }

            const uint32_t stride = batch.vertexStride ? batch.vertexStride : static_cast<uint32_t>(sizeof(VertexMeshStatic));
            if (batch.vertexBuffer != lastVB || stride != lastStride)
            {
                nri::VertexBufferDesc vbDesc = {};
                vbDesc.buffer = batch.vertexBuffer;
                vbDesc.offset = 0;
                vbDesc.stride = stride;
                nri.CmdSetVertexBuffers(*cmd, 0, &vbDesc, 1);
                lastVB = batch.vertexBuffer;
                lastStride = stride;
            }
            if (batch.indexBuffer != lastIB)
            {
                nri.CmdSetIndexBuffer(*cmd, *batch.indexBuffer, 0, nri::IndexType::UINT32);
                lastIB = batch.indexBuffer;
            }

            nri::SetRootConstantsDesc rootConstDesc = {};
            rootConstDesc.rootConstantIndex = 0;
            rootConstDesc.data = &baseOffset;
            rootConstDesc.size = sizeof(baseOffset);
            rootConstDesc.offset = 0;
            rootConstDesc.bindPoint = nri::BindPoint::GRAPHICS;
            nri.CmdSetRootConstants(*cmd, rootConstDesc);

            nri::DrawIndexedDesc drawDesc = {};
            drawDesc.indexNum = batch.indexCount;
            drawDesc.instanceNum = batch.GetInstanceCount();
            nri.CmdDrawIndexed(*cmd, drawDesc);

            Renderer::Stats.shadowDrawCallCount++;
        }

        if (startedRendering)
            csmFramebuffer->EndRendering(cmd);

        return true;
    }


    template<typename MeshT>
    void SceneRenderer::DrawMeshShadow(nri::CommandBuffer *cmd, FrameContext *frameContext, RenderTarget *csmFramebuffer,
        const Ref<MeshT> &mesh, const glm::mat4 &parentTransform, const glm::mat4 &normalMatrix, uint32_t objectID,
        const std::vector<glm::mat4> &boneTransforms, const std::vector<Mesh_GPUData> &cachedInstanceTransforms,
        const Ref<GraphicsPipeline> &csmPSO, uint32_t cascadeIndex, entt::entity entity, const std::string &socketName, uint32_t selectedLOD)
    {
        if (!csmFramebuffer || !csmPSO || !csmPSO->GetHandle())
            return;

        constexpr bool isSkeletal = std::is_same_v<MeshT, SkeletalMesh>;

        const auto &instances = mesh->GetMeshInstances();
        for (const auto &meshInstance : instances)
        {
            auto &primitive = meshInstance->GetPrimitive();
            if (primitive && (!primitive->vertexBuffer || !primitive->indexBuffer))
                primitive->WriteBuffer(csmFramebuffer->IsRendering() ? nullptr : cmd);
        }

        const bool startedRendering = !csmFramebuffer->IsRendering();
        if (startedRendering)
            csmFramebuffer->BeginRendering(cmd, false, false);

        const auto &nri = DeviceManager::GetInstance()->GetCoreInterface();
        Ref<BindingSet> meshBindingSet = isSkeletal
            ? frameContext->animatedMeshCSMBindingSet[cascadeIndex]
            : frameContext->staticMeshCSMBindingSet[cascadeIndex];
        if (!meshBindingSet || !meshBindingSet->GetHandle())
        {
            if (startedRendering)
                csmFramebuffer->EndRendering(cmd);
            return;
        }

        nri.CmdSetPipelineLayout(*cmd, nri::BindPoint::GRAPHICS, *csmPSO->GetPipelineLayout());
        nri.CmdSetPipeline(*cmd, *csmPSO->GetHandle());
        nri::SetDescriptorSetDesc set0 = { 0, meshBindingSet->GetHandle(), nri::BindPoint::GRAPHICS };
        nri.CmdSetDescriptorSet(*cmd, set0);

        for (size_t idx = 0; idx < instances.size(); ++idx)
        {
            auto &meshInstance = instances[idx];

            auto &primitive = meshInstance->GetPrimitive();
            if (!primitive || !primitive->vertexBuffer || !primitive->indexBuffer)
                continue;

            Mesh_GPUData gpuData;
            if (idx < cachedInstanceTransforms.size())
            {
                gpuData = cachedInstanceTransforms[idx];
            }
            else
            {
                glm::mat4 meshTransform = meshInstance->global;
                if constexpr (isSkeletal)
                {
                    if (meshInstance->linkedJointIndex >= 0 && !boneTransforms.empty())
                    {
                        const auto ji = static_cast<size_t>(meshInstance->linkedJointIndex);
                        if (ji < boneTransforms.size())
                        {
                            meshTransform = boneTransforms[ji] * meshTransform;
                        }
                    }
                }
                gpuData.transformation = parentTransform * meshTransform;
                gpuData.objectID = objectID;
                gpuData.normal = normalMatrix;
            }

            const uint32_t PushConstant_ObjectIndex = GetOrAllocateObjectIndex(cmd, frameContext, gpuData,
                boneTransforms, isSkeletal, idx, entity, socketName);

            const Ref<IndexBuffer> lodIB = primitive->GetLODIndexBuffer(selectedLOD);
            const Ref<IndexBuffer> &activeIB = lodIB ? lodIB : primitive->indexBuffer;

            constexpr uint32_t vertexStride = isSkeletal ? static_cast<uint32_t>(sizeof(VertexMeshAnim)) : static_cast<uint32_t>(sizeof(VertexMeshStatic));
            nri::VertexBufferDesc vbDesc = {};
            vbDesc.buffer = primitive->vertexBuffer->GetHandle();
            vbDesc.offset = 0;
            vbDesc.stride = vertexStride;
            nri.CmdSetVertexBuffers(*cmd, 0, &vbDesc, 1);
            nri.CmdSetIndexBuffer(*cmd, *activeIB->GetHandle(), 0, nri::IndexType::UINT32);

            uint32_t rootConstantVal = PushConstant_ObjectIndex;
            if constexpr (!isSkeletal)
            {
                rootConstantVal = frameContext->instanceIndexAllocator.Allocate(cmd, &PushConstant_ObjectIndex, 1);
            }

            nri::SetRootConstantsDesc rootConstDesc = {};
            rootConstDesc.rootConstantIndex = 0;
            rootConstDesc.data = &rootConstantVal;
            rootConstDesc.size = sizeof(rootConstantVal);
            rootConstDesc.offset = 0;
            rootConstDesc.bindPoint = nri::BindPoint::GRAPHICS;
            nri.CmdSetRootConstants(*cmd, rootConstDesc);

            const uint32_t idxCount = activeIB->GetCount();
            nri::DrawIndexedDesc drawDesc = {};
            drawDesc.indexNum = idxCount;
            drawDesc.instanceNum = 1;
            nri.CmdDrawIndexed(*cmd, drawDesc);

            Renderer::Stats.shadowDrawCallCount++;
        }

        if (startedRendering)
            csmFramebuffer->EndRendering(cmd);
    }


    template void SceneRenderer::DrawMeshShadow<StaticMesh>(
        nri::CommandBuffer *, FrameContext *, RenderTarget *, const Ref<StaticMesh> &, const glm::mat4 &, const glm::mat4 &, uint32_t,
        const std::vector<glm::mat4> &, const std::vector<Mesh_GPUData> &, const Ref<GraphicsPipeline> &, uint32_t, entt::entity, const std::string &, uint32_t);

    template void SceneRenderer::DrawMeshShadow<SkeletalMesh>(
        nri::CommandBuffer *, FrameContext *, RenderTarget *, const Ref<SkeletalMesh> &, const glm::mat4 &, const glm::mat4 &, uint32_t,
        const std::vector<glm::mat4> &, const std::vector<Mesh_GPUData> &, const Ref<GraphicsPipeline> &, uint32_t, entt::entity, const std::string &, uint32_t);

}
