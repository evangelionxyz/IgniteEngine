// Copyright (c) 2026 Evangelion Manuhutu

#include "ignite_pch.hpp"
#include "ignite/graphics/texture_streamer.hpp"
#include "scene_renderer_internal.hpp"

namespace ignite
{
    void SceneRenderer::ColorPass(nri::CommandBuffer *cmd, ICamera *camera, FrameContext *frameContext, RenderTarget *framebuffer, RenderTarget *selectionFramebuffer, bool drawDebug, bool has2D, bool drawSky, bool &sceneColorCleared, bool &sceneDepthCleared)
    {
        IGN_PROFILE_FUNCTION();

        Frustum frustum(camera);

        std::unordered_set<Material *> uploadedMaterialsThisPass;

        if (m_RuntimeMaterial)
        {
            RetainAssetForCurrentCommandBuffer(m_RuntimeMaterial);
            m_RuntimeMaterial->UpdateBindingSet(GetEnvironmentMapColorTexture(), GetCascadedShadowMapDepthTexture());
        }

        // Static
        auto staticPSO = GetStaticPSO(framebuffer, sceneRenderSettings.fillMode);
        auto staticTransparentPSO = GetStaticTransparentPSO(framebuffer, sceneRenderSettings.fillMode);

        // Animated
        auto animatedPSO = GetAnimatedPSO(framebuffer, sceneRenderSettings.fillMode);
        auto animatedTransparentPSO = GetAnimatedTransparentPSO(framebuffer, sceneRenderSettings.fillMode);

        std::vector<TransparentDrawCall> transparentDrawCalls;

        // Static Meshes — collected from pre-extracted FramePacket into the batch builder for instanced dispatch
        {
            IGN_PROFILE_SCOPE("SceneRenderer::StaticMeshColor::BatchCollect");

            m_OpaqueBatchBuilder.Clear();

            const size_t staticCount = m_FramePacket.staticMeshes.size();
            if (staticCount > 0 && m_FramePacket.vgeomHandledAllStaticSubmeshes)
            {
                Renderer::Stats.staticMeshCount += m_FramePacket.stats.visibleStaticMeshes;
            }
            else if (staticCount > 0)
            {
                m_FramePacket.stats.visibleStaticMeshes = 0u;
                FramePacket::CullAABBsParallel(frustum, m_FramePacket.staticMeshAABBs, m_FramePacket.visibilityScratch);

                for (size_t cIdx = 0; cIdx < staticCount; ++cIdx)
                {
                    if (!m_FramePacket.visibilityScratch[cIdx])
                        continue;

                    const StaticMeshPacketItem &item = m_FramePacket.staticMeshes[cIdx];
                    if (!item.mesh || !item.component)
                        continue;

                    m_FramePacket.stats.visibleStaticMeshes++;

                    // For each sub-mesh primitive, look up the pre-allocated object index and submit to batch builder
                    const auto &instances = item.mesh->GetMeshInstances();
                    for (size_t idx = 0; idx < instances.size() && idx < item.instanceCount; ++idx)
                    {
                        const size_t flatSubIdx = item.firstObjectIndexOffset + idx;
                        if (flatSubIdx < m_FramePacket.vgeomHandledSubmeshes.size() && m_FramePacket.vgeomHandledSubmeshes[flatSubIdx] != 0u)
                            continue;

                        auto &meshInstance = instances[idx];
                        auto &primitive = meshInstance->GetPrimitive();
                        if (!primitive)
                            continue;
                        if (!primitive->vertexBuffer || !primitive->indexBuffer)
                            primitive->WriteBuffer(framebuffer->IsRendering() ? nullptr : cmd);
                        if (!primitive->vertexBuffer || !primitive->indexBuffer)
                            continue;

                        const AABB *subAABBPtr = ((item.firstObjectIndexOffset + idx) < m_FramePacket.staticSubmeshAABBs.size())
                            ? &m_FramePacket.staticSubmeshAABBs[item.firstObjectIndexOffset + idx]
                            : nullptr;
                        if (item.instanceCount > 1 && subAABBPtr && !frustum.IsAABBVisible(*subAABBPtr))
                            continue;

                        const uint32_t objectIndex = m_FramePacket.staticMeshObjectIndices[item.firstObjectIndexOffset + idx];

                        const AssetHandle matHandle = item.component->ResolveMaterialHandle(idx, meshInstance->GetMaterialAssetHandle());
                        Ref<Material> material = ResolveMeshMaterial(matHandle);
                        if (material)
                        {
                            if (uploadedMaterialsThisPass.insert(material.get()).second)
                            {
                                material->UploadToGpu(cmd);
                            }
                            if (material->baseColorTextureHandle != AssetHandle(0)
                                || material->normalTextureHandle != AssetHandle(0)
                                || material->metallicTextureHandle != AssetHandle(0)
                                || material->roughnessTextureHandle != AssetHandle(0))
                            {
                                const AABB &bounds = subAABBPtr ? *subAABBPtr : m_FramePacket.staticMeshAABBs[cIdx];
                                const glm::vec3 subCenter = subAABBPtr ? subAABBPtr->GetCenter() : glm::vec3(item.worldMatrix[3]);
                                const float camDist = glm::length(subCenter - camera->position);
                                const float boundRadius = std::max(0.1f, glm::length(bounds.max - bounds.min) * 0.5f);
                                const float projScaleY = std::max(0.1f, std::abs(m_FramePacket.projection[1][1]));
                                const float screenCoverage = glm::clamp((boundRadius * projScaleY) / std::max(camDist, 0.1f), 0.01f, 1.0f);
                                const AssetHandle texHandles[4] = {
                                    material->baseColorTextureHandle,
                                    material->normalTextureHandle,
                                    material->metallicTextureHandle,
                                    material->roughnessTextureHandle
                                };
                                for (AssetHandle th : texHandles)
                                {
                                    if (th != AssetHandle(0))
                                    {
                                        if (Ref<Texture> tex = ResolveAsset<Texture>(th))
                                            TextureStreamer::RequestTexture(tex, camDist, screenCoverage);
                                    }
                                }
                            }
                        }
                        else if (m_RuntimeMaterial)
                        {
                            if (uploadedMaterialsThisPass.insert(m_RuntimeMaterial.get()).second)
                                m_RuntimeMaterial->UploadToGpu(cmd);
                        }

                        const Ref<BindingSet> materialBindingSet = (material && material->GetBindingSet())
                            ? material->GetBindingSet()
                            : (m_RuntimeMaterial ? m_RuntimeMaterial->GetBindingSet() : nullptr);

                        if (!materialBindingSet)
                            continue;

                        MaterialType matType = material ? material->GetType() : (m_RuntimeMaterial ? m_RuntimeMaterial->GetType() : MaterialType::Opaque);
                        nri::CullMode matCullMode = material ? material->GetCullMode() : nri::CullMode::FRONT;

                        const Ref<IndexBuffer> lodIB = primitive->GetLODIndexBuffer(item.selectedLOD);
                        const Ref<IndexBuffer> &activeIB = lodIB ? lodIB : primitive->indexBuffer;
                        const uint32_t lodIndexCount = activeIB->GetCount();
                        nri::Buffer *lodIBHandle = activeIB->GetHandle();

                        if (matType == MaterialType::Transparent)
                        {
                            TransparentDrawCall dc;
                            dc.meshBindingSet = frameContext->staticMeshBindingSet;
                            dc.materialBindingSet = materialBindingSet;
                            dc.vertexBuffer = primitive->vertexBuffer->GetHandle();
                            dc.indexBuffer = lodIBHandle;
                            dc.indexCount = lodIndexCount;
                            dc.pushConstants_ObjectIndex = objectIndex;

                            const AABB worldAABB = subAABBPtr ? *subAABBPtr : meshInstance->localAABB.Transform(item.worldMatrix);
                            glm::vec3 worldCenter = worldAABB.GetCenter();
                            dc.distanceToCamera = glm::dot(worldCenter - camera->position, camera->GetForwardDirection());

                            dc.isSkeletal = false;
                            dc.gpuData.transformation = item.worldMatrix;
                            dc.gpuData.normal = item.normalMatrix;
                            dc.gpuData.objectID = item.objectID;
                            dc.meshInstance = meshInstance;
                            dc.cullMode = matCullMode;
                            transparentDrawCalls.push_back(dc);
                            continue;
                        }

                        const bool masked = (matType == MaterialType::Masked);
                        auto meshPSO = GetStaticPSO(framebuffer, sceneRenderSettings.fillMode, matCullMode, masked);

                        const glm::vec3 subCenter = subAABBPtr ? subAABBPtr->GetCenter() : glm::vec3(item.worldMatrix[3]);
                        const glm::vec3 toCam = subCenter - camera->position;
                        const float distSq = glm::dot(toCam, toCam);

                        BatchKey key;
                        key.vertexBuffer = *primitive->vertexBuffer;
                        key.indexBuffer = lodIBHandle;
                        key.meshBindingSet = frameContext->staticMeshBindingSet->GetHandle();
                        key.materialBindingSet = materialBindingSet->GetHandle();
                        key.pipeline = meshPSO ? meshPSO->GetHandle() : nullptr;

                        m_OpaqueBatchBuilder.Submit(
                            key, *primitive->vertexBuffer, *activeIB,
                            frameContext->staticMeshBindingSet,
                            materialBindingSet, meshPSO,
                            lodIndexCount, objectIndex, sizeof(VertexMeshStatic), distSq, subAABBPtr);
                    }
                    Renderer::Stats.staticMeshCount++;
                }
            }

            // Terrain Meshes from FramePacket
            for (const TerrainPacketItem &tItem : m_FramePacket.terrains)
            {
                if (!tItem.component)
                    continue;

                auto cacheIt = m_EntityObjectIndexCache.find(tItem.entity);
                if (cacheIt == m_EntityObjectIndexCache.end())
                    continue;

                Material *material = tItem.material;
                if (material && uploadedMaterialsThisPass.insert(material).second)
                    material->UploadToGpu(cmd);

                if (material && !material->UpdateBindingSet(GetEnvironmentMapColorTexture(), GetCascadedShadowMapDepthTexture()))
                    continue;

                Ref<BindingSet> materialBindingSet = (material && material->GetBindingSet())
                    ? material->GetBindingSet() : nullptr;

                Ref<GraphicsPipeline> terrainPSO = nullptr;
                if (materialBindingSet)
                {
                    const bool terrainMasked = material && material->GetType() == MaterialType::Masked;
                    terrainPSO = terrainMasked
                        ? GetStaticPSO(framebuffer, sceneRenderSettings.fillMode, nri::CullMode::FRONT, true)
                        : staticPSO;
                }
                else
                {
                    auto *tcMut = const_cast<TerrainComponent *>(tItem.component);
                    const Ref<Texture> envTex = GetEnvironmentMapColorTexture();
                    const Ref<Texture> csmTex = GetCascadedShadowMapDepthTexture();
                    nri::Descriptor *defSampler = m_RuntimeMaterial ? m_RuntimeMaterial->sampler : nullptr;
                    if (TerrainMaterialUtils::EnsureTerrainBindingSet(
                            *tcMut,
                            Renderer::GetPipelineLayout(EBindingLayout::MATERIAL),
                            envTex,
                            csmTex,
                            defSampler,
                            csmTex ? csmTex->GetSampler() : nullptr))
                    {
                        materialBindingSet = tcMut->terrainBindingSet;
                        terrainPSO = GetTerrainPSO(framebuffer, sceneRenderSettings.fillMode, nri::CullMode::FRONT);
                    }
                    else if (m_RuntimeMaterial && m_RuntimeMaterial->GetBindingSet())
                    {
                        materialBindingSet = m_RuntimeMaterial->GetBindingSet();
                        terrainPSO = staticPSO;
                    }
                }

                if (!materialBindingSet || !terrainPSO)
                    continue;

                if (cacheIt == m_EntityObjectIndexCache.end() || cacheIt->second.empty())
                    continue;

                const uint32_t objectIndex = cacheIt->second[0];
                auto &chunks = const_cast<TerrainComponent *>(tItem.component)->chunks;
                std::vector<uint32_t> chunkLods(chunks.size(), 0u);
                for (size_t idx = 0; idx < chunks.size(); ++idx)
                {
                    chunkLods[idx] = TerrainRenderer::SelectChunkLOD(
                        chunks[idx], tItem.worldMatrix, camera->position,
                        static_cast<float>(m_FramePacket.viewportHeight),
                        glm::radians(camera->fov),
                        tItem.component->lodMaxPixelError,
                        tItem.component->lodBias,
                        tItem.component->lodLevels,
                        chunks[idx].activeLod);
                }
                TerrainRenderer::RelaxChunkLODs(chunkLods, tItem.component->chunkCount);

                if (tItem.component->enableTileStreaming)
                {
                    const glm::vec3 camLocal = glm::vec3(glm::inverse(tItem.worldMatrix) * glm::vec4(camera->position, 1.0f));
                    m_TerrainRenderer->UpdateTileStreaming(*const_cast<TerrainComponent *>(tItem.component), camLocal);
                }

                for (size_t idx = 0; idx < chunks.size(); ++idx)
                {
                    auto &chunk = chunks[idx];
                    if (!chunk.primitive || !chunk.primitive->vertexBuffer || !chunk.primitive->indexBuffer)
                        continue;

                    if (TerrainCulling::TestChunkVisibility(
                            chunk, tItem.worldMatrix, frustum, camera->position,
                            tItem.component->maxVisibleDistance,
                            tItem.component->enableFrustumCulling,
                            tItem.component->enableHorizonCulling,
                            false) != TerrainCullResult::Visible)
                    {
                        m_FramePacket.stats.terrainChunksCulled++;
                        continue;
                    }

                    const uint32_t lod = chunkLods[idx];
                    chunk.activeLod = lod;

                    const uint8_t coarseMask = TerrainRenderer::ComputeCoarseNeighborMask(
                        chunk.gridX, chunk.gridZ, tItem.component->chunkCount, chunkLods);
                    Ref<IndexBuffer> ib;
                    uint32_t idxCount = 0;
                    TerrainRenderer::GetOrBuildStitchedLODBuffer(cmd, *tItem.component, chunk, lod, coarseMask, ib, idxCount);
                    if (!ib || idxCount == 0u)
                        continue;

                    const AABB worldBounds = chunk.bounds.Transform(tItem.worldMatrix);
                    const glm::vec3 toCam = worldBounds.GetCenter() - camera->position;
                    const float distSq = glm::dot(toCam, toCam);

                    BatchKey key;
                    key.vertexBuffer = *chunk.primitive->vertexBuffer;
                    key.indexBuffer = *ib;
                    key.meshBindingSet = frameContext->staticMeshBindingSet->GetHandle();
                    key.materialBindingSet = materialBindingSet->GetHandle();
                    key.pipeline = terrainPSO ? terrainPSO->GetHandle() : nullptr;

                    m_OpaqueBatchBuilder.Submit(
                        key, *chunk.primitive->vertexBuffer, *ib,
                        frameContext->staticMeshBindingSet,
                        materialBindingSet, terrainPSO,
                        idxCount, objectIndex, sizeof(VertexMeshStatic), distSq, &worldBounds);

                    m_FramePacket.stats.terrainChunksDrawn++;
                    m_FramePacket.stats.terrainTrianglesDrawn += idxCount / 3u;
                    if (lod < 5u)
                        m_FramePacket.stats.terrainChunksPerLod[lod]++;
                }
            }

            // Flush all opaque static mesh batches (GPU indirect culling when enabled, CPU fallback otherwise)
            // Keep the dynamic rendering pass open across skeletal, sky, grid, and transparent draws so we
            // don't emit mid-pass SHADER_RESOURCE transitions / LoadOp::LOAD stalls.
            const bool flushedOpaque = (sceneRenderSettings.enableGPUCulling && m_ActiveGPUCuller && m_ActiveGPUCuller->IsSupported() && !framebuffer->IsRendering())
                ? FlushOpaqueBatchesIndirect(cmd, camera, frameContext, framebuffer, !sceneColorCleared, !sceneDepthCleared, !m_ColorPassDepthReadOnly, true)
                : FlushOpaqueBatches(cmd, frameContext, framebuffer, !sceneColorCleared, !sceneDepthCleared, !m_ColorPassDepthReadOnly, true);
            if (flushedOpaque)
            {
                sceneColorCleared = true;
                sceneDepthCleared = true;
            }
        }

        if (framebuffer && !sceneColorCleared)
        {
            framebuffer->BeginRendering(cmd, true, !sceneDepthCleared);
            sceneColorCleared = true;
            sceneDepthCleared = true;
        }

        // Skeletal Meshes from FramePacket
        {
            IGN_PROFILE_SCOPE("SceneRenderer::SkeletalMeshColor");

            const size_t skelCount = m_FramePacket.skeletalMeshes.size();
            if (skelCount > 0)
            {
                m_FramePacket.visibilityScratch.resize(skelCount);
                frustum.IsAABBVisibleBatch(m_FramePacket.skeletalMeshAABBs.data(), skelCount, m_FramePacket.visibilityScratch.data());

                if (framebuffer && !framebuffer->IsRendering())
                    framebuffer->BeginRendering(cmd, false, false);

                for (size_t cIdx = 0; cIdx < skelCount; ++cIdx)
                {
                    if (!m_FramePacket.visibilityScratch[cIdx])
                        continue;

                    const SkeletalMeshPacketItem &item = m_FramePacket.skeletalMeshes[cIdx];
                    if (!item.mesh || !item.component)
                        continue;

                    Ref<SkeletalMesh> skeletalMesh = ResolveAsset<SkeletalMesh>(item.component->handle);
                    if (!skeletalMesh)
                        continue;

                    m_FramePacket.stats.visibleSkeletalMeshes++;

                    DrawMesh(cmd, frameContext, framebuffer, skeletalMesh, item.worldMatrix, item.normalMatrix, item.objectID,
                        item.component->finalBoneTransforms, item.component->cachedInstanceTransforms,
                        camera, animatedPSO, transparentDrawCalls, uploadedMaterialsThisPass, item.entity, "", &item.component->materialOverrides, item.selectedLOD);
                    Renderer::Stats.skeletalMeshCount++;

                    // --- SOCKET SYSTEM: Render attached meshes ---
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
                                    DrawMesh(cmd, frameContext, framebuffer, attachedMesh, socketWorld, normalMatrix, item.objectID,
                                        item.component->finalBoneTransforms, std::vector<Mesh_GPUData>(),
                                        camera, animatedPSO, transparentDrawCalls, uploadedMaterialsThisPass, item.entity, socketName, nullptr, item.selectedLOD);
                                }
                                else if (attachedMeshAsset->GetAssetType() == AssetType::StaticMesh)
                                {
                                    auto attachedMesh = attachedMeshAsset->As<StaticMesh>();
                                    DrawMesh(cmd, frameContext, framebuffer, attachedMesh, socketWorld, normalMatrix, item.objectID,
                                        std::vector<glm::mat4>(), std::vector<Mesh_GPUData>(),
                                        camera, staticPSO, transparentDrawCalls, uploadedMaterialsThisPass, item.entity, socketName);
                                }
                            }
                        }
                    }
                }
            }
        }

        // Sky/environment: drawn after opaque geometry so the depth buffer rejects
        // every pixel the scene already covered. The sky shader writes a constant
        // far-plane depth, so it only shades pixels still at the cleared depth.
        if (drawSky && framebuffer && m_WorldEnvironment && m_WorldEnvironment->environment)
        {
            GPUTimer &gpuTimer = m_GPUTimers[GetActiveCommandBufferSlotIndex()];
            const uint32_t skyZone = gpuTimer.BeginZone(cmd, "SkyPass");
            const Ref<GraphicsPipeline> envPSO = GetEnvironmentPSO(framebuffer, sceneRenderSettings.fillMode);
            if (m_WorldEnvironment->environment->Draw(cmd, framebuffer, envPSO,
                frameContext->cameraBuffer, frameContext->sceneBuffer,
                !sceneColorCleared, !sceneDepthCleared))
            {
                sceneColorCleared = true;
                sceneDepthCleared = true;
            }
            gpuTimer.EndZone(cmd, skyZone);
        }

        // Draw editor-only GI probes directly into scene framebuffer before transparent meshes
        if (drawDebug && sceneRenderSettings.showGIProbes)
        {
            if (framebuffer && framebuffer->IsRendering())
                framebuffer->EndRendering(cmd, false);
            RenderDebugProbes(cmd, framebuffer, frameContext);
        }

        // Transparent sub-pass: sorted back-to-front, alpha blending, no depth write
        if (!transparentDrawCalls.empty())
        {
            IGN_PROFILE_SCOPE("SceneRenderer::TransparentMeshes");

            // Sort back-to-front (farthest first)
            std::ranges::sort(transparentDrawCalls, [](const TransparentDrawCall &a, const TransparentDrawCall &b) {
                if (a.distanceToCamera != b.distanceToCamera)
                    return a.distanceToCamera > b.distanceToCamera;
                return a.pushConstants_ObjectIndex < b.pushConstants_ObjectIndex;
            });

            if (framebuffer && !framebuffer->IsRendering())
                framebuffer->BeginRendering(cmd, false, false);

            const auto &nri = DeviceManager::GetInstance()->GetCoreInterface();
            for (const auto &dc : transparentDrawCalls)
            {
                auto pipeline = dc.isSkeletal
                    ? GetAnimatedTransparentPSO(framebuffer, sceneRenderSettings.fillMode, dc.cullMode)
                    : GetStaticTransparentPSO(framebuffer, sceneRenderSettings.fillMode, dc.cullMode);
                if (!pipeline || !pipeline->GetHandle() || !dc.meshBindingSet || !dc.materialBindingSet)
                    continue;

                nri.CmdSetPipelineLayout(*cmd, nri::BindPoint::GRAPHICS, *pipeline->GetPipelineLayout());
                nri.CmdSetPipeline(*cmd, *pipeline->GetHandle());

                nri::SetDescriptorSetDesc set0 = { 0, dc.meshBindingSet->GetHandle(), nri::BindPoint::GRAPHICS };
                nri::SetDescriptorSetDesc set1 = { 1, dc.materialBindingSet->GetHandle(), nri::BindPoint::GRAPHICS };
                nri::SetDescriptorSetDesc set2 = { 2, BindlessSystem::GetDescriptorSet(), nri::BindPoint::GRAPHICS };
                nri.CmdSetDescriptorSet(*cmd, set0);
                nri.CmdSetDescriptorSet(*cmd, set1);
                nri.CmdSetDescriptorSet(*cmd, set2);

                const uint32_t vertexStride = dc.isSkeletal ? static_cast<uint32_t>(sizeof(VertexMeshAnim)) : static_cast<uint32_t>(sizeof(VertexMeshStatic));
                nri::VertexBufferDesc vbDesc = {};
                vbDesc.buffer = dc.vertexBuffer;
                vbDesc.offset = 0;
                vbDesc.stride = vertexStride;
                nri.CmdSetVertexBuffers(*cmd, 0, &vbDesc, 1);
                nri.CmdSetIndexBuffer(*cmd, *dc.indexBuffer, 0, nri::IndexType::UINT32);

                uint32_t rootConstantVal = dc.pushConstants_ObjectIndex;
                if (!dc.isSkeletal)
                {
                    rootConstantVal = frameContext->instanceIndexAllocator.Allocate(cmd, &dc.pushConstants_ObjectIndex, 1);
                }

                nri::SetRootConstantsDesc rootConstDesc = {};
                rootConstDesc.rootConstantIndex = 0;
                rootConstDesc.data = &rootConstantVal;
                rootConstDesc.size = sizeof(uint32_t);
                rootConstDesc.offset = 0;
                rootConstDesc.bindPoint = nri::BindPoint::GRAPHICS;
                nri.CmdSetRootConstants(*cmd, rootConstDesc);

                nri::DrawIndexedDesc drawDesc = {};
                drawDesc.indexNum = dc.indexCount;
                drawDesc.instanceNum = 1;
                nri.CmdDrawIndexed(*cmd, drawDesc);

                Renderer::Stats.drawCallCount++;
                Renderer::Stats.indexCount3D += dc.indexCount;
            }
        }

        if (framebuffer && framebuffer->IsRendering())
            framebuffer->EndRendering(cmd);

        // Particle Systems Pass (Smoke, Fire, Sparks, etc.)
        {
            IGN_PROFILE_SCOPE("SceneRenderer::ColorPass::ParticleSystems");
            auto particleView = m_Scene->registry->view<TransformComponent, RenderingComponent, ParticleSystemComponent>();
            for (entt::entity e : particleView)
            {
                auto [tr, rc, pc] = particleView.get<TransformComponent, RenderingComponent, ParticleSystemComponent>(e);
                if (!rc.visible || !pc.isPlaying || !pc.system)
                    continue;

                const uint32_t objectID = static_cast<uint32_t>(static_cast<uint64_t>(m_Scene->registry->get<IDComponent>(e).uuid));
                pc.system->Render(cmd, camera, framebuffer, pc.settings, objectID);
            }
        }

        // 2D Pass
        if (has2D)
        {
            std::vector<PointLight2D_GPUData> pointLights2D;
            {
                IGN_PROFILE_SCOPE("SceneRenderer::2DPass::PointLightsView");

                auto pointLight2DView = m_Scene->registry->view<TransformComponent, RenderingComponent, PointLight2DComponent>();
                for (entt::entity e : pointLight2DView)
                {
                    const auto &[tr, rc, light] = m_Scene->registry->get<TransformComponent, RenderingComponent, PointLight2DComponent>(e);

                    if (!rc.visible || !light.enabled)
                        continue;

                    PointLight2D_GPUData gpuLight;
                    gpuLight.position = glm::vec4(tr.world.translation, 1.0f);
                    gpuLight.color = light.color;
                    gpuLight.radius = light.radius;
                    gpuLight.intensity = light.intensity;
                    pointLights2D.push_back(gpuLight);
                }
            }

            m_Renderer2D->SetPointLights2D(pointLights2D);
            m_Renderer2D->Begin(cmd);
            {
                IGN_PROFILE_SCOPE("SceneRenderer::2DPass::Circle2DView");

                auto circle2DView = m_Scene->registry->view<TransformComponent, RenderingComponent, Circle2DComponent>();
                for (entt::entity e : circle2DView)
                {
                    const auto &[tr, rc, circle] = m_Scene->registry->get<TransformComponent, RenderingComponent, Circle2DComponent>(e);
                    if (!rc.visible)
                        continue;

                    const uint32_t objectID = static_cast<uint32_t>(static_cast<uint64_t>(m_Scene->registry->get<IDComponent>(e).uuid));
                    m_Renderer2D->DrawCircle(tr.world.GetMatrix(), circle.color, circle.thickness, circle.fade, objectID);
                }
            }
            {
                IGN_PROFILE_SCOPE("SceneRenderer::2DPass::Quad2DView");
                auto quad2DView = m_Scene->registry->view<TransformComponent, RenderingComponent, Sprite2DComponent>();
                for (entt::entity e : quad2DView)
                {
                    const auto &[tr, rc, sprite] = m_Scene->registry->get<TransformComponent, RenderingComponent, Sprite2DComponent>(e);
                    if (!rc.visible)
                        continue;

                    const uint32_t objectID = static_cast<uint32_t>(static_cast<uint64_t>(m_Scene->registry->get<IDComponent>(e).uuid));

                    // Copy UV
                    glm::vec2 uv0 = sprite.uv0;
                    glm::vec2 uv1 = sprite.uv1;

                    if (sprite.flipY)
                    {
                        std::swap(uv0.y, uv1.y);
                    }

                    if (sprite.flipX)
                    {
                        std::swap(uv0.x, uv1.x);
                    }

                    // Find material if available (use frame cache avoids repeated AssetManager map lookups)
                    Ref<Material2D> mat2d = ResolveAsset<Material2D>(sprite.materialHandle);

                    // Render with Material2D
                    if (mat2d)
                    {
                        Ref<Texture> texture = ResolveAsset<Texture>(mat2d->textureHandle);
                        m_Renderer2D->DrawQuad(tr.world.GetMatrix(), mat2d->data.baseColor,
                            mat2d->data.additiveColor, mat2d->data.type, texture, uv0, uv1,
                            mat2d->data.tilingFactor, objectID);
                    }
                    else // Render with default
                    {
                        Ref<Texture> texture = ResolveAsset<Texture>(sprite.handle);
                        m_Renderer2D->DrawQuad(tr.world.GetMatrix(), sprite.color,
                            texture, uv0, uv1, sprite.tilingFactor, objectID);
                    }

                }
            }

            {
                IGN_PROFILE_SCOPE("SceneRenderer::2DPass::TextView");

                const glm::mat4 camView = camera ? camera->GetView() : glm::mat4(1.0f);
                const glm::vec3 camRight(camView[0][0], camView[1][0], camView[2][0]);
                const glm::vec3 camUp(camView[0][1], camView[1][1], camView[2][1]);
                const glm::vec3 camFwd = glm::cross(camRight, camUp);
                glm::mat4 billboardRot(1.0f);
                billboardRot[0] = glm::vec4(camRight, 0.0f);
                billboardRot[1] = glm::vec4(camUp, 0.0f);
                billboardRot[2] = glm::vec4(camFwd, 0.0f);

                auto textView = m_Scene->registry->view<TransformComponent, RenderingComponent, TextComponent>();
                for (entt::entity e : textView)
                {
                    const auto &[tr, rc, text] = m_Scene->registry->get<TransformComponent, RenderingComponent, TextComponent>(e);
                    if (!rc.visible || text.screenSpace || text.text.empty())
                        continue;

                    const uint32_t objectID = static_cast<uint32_t>(static_cast<uint64_t>(m_Scene->registry->get<IDComponent>(e).uuid));

                    Ref<Font> font = text.fontHandle != AssetHandle(0) ? ResolveAsset<Font>(text.fontHandle) : nullptr;
                    if (!font)
                        font = Renderer::GetDefaultFont();
                    if (!font || !font->IsReady())
                        continue;

                    Ref<Texture> fontAtlas = font->GetAtlasTexture();
                    if (!fontAtlas || !fontAtlas->IsReady())
                        continue;
                     
                    glm::vec4 textColor = text.color;
                    if (text.material2dHandle != AssetHandle(0))
                    {
                        if (auto material2d = ResolveAsset<Material2D>(text.material2dHandle))
                        {
                            textColor = text.color + material2d->data.baseColor;
                        }
                    }

                    const glm::mat4 worldMat = text.billboard
                        ? (glm::translate(glm::mat4(1.0f), tr.world.translation) * billboardRot * glm::scale(glm::mat4(1.0f), tr.world.scale))
                        : tr.world.GetMatrix();

                    m_Renderer2D->DrawString(text.text, font, textColor, worldMat, text.kerning, text.lineSpacing, objectID, false, text.centerAlign);
                }
            }

            // Clickable editor viewport billboard icons for cameras, lights, and volumes
            if (drawDebug && !m_FramePacket.isGameCamera && sceneRenderSettings.showWorldIcons && (!m_Scene || !m_Scene->IsPlaying()))
            {
                IGN_PROFILE_SCOPE("SceneRenderer::2DPass::WorldIcons");
                EnsureWorldIconsLoaded(cmd);

                std::vector<WorldIconEntry> icons;
                CollectWorldIconEntries(m_Scene.get(), camera, std::max(1u, framebuffer->GetHeight()), m_SelectedEntities, icons);
                if (!icons.empty() && camera)
                {
                    const glm::mat4 invView = glm::inverse(camera->GetView());
                    const glm::vec3 camPos = glm::vec3(invView[3]);
                    const glm::vec3 camRight = glm::normalize(glm::vec3(invView[0]));
                    const glm::vec3 camUp = glm::normalize(glm::vec3(invView[1]));
                    const glm::vec3 camFwd = glm::normalize(glm::vec3(invView[2]));

                    std::sort(icons.begin(), icons.end(), [&](const WorldIconEntry &a, const WorldIconEntry &b)
                    {
                        return glm::distance2(camPos, a.worldPos) > glm::distance2(camPos, b.worldPos);
                    });

                    glm::mat4 billboardRot(1.0f);
                    billboardRot[0] = glm::vec4(camRight, 0.0f);
                    billboardRot[1] = glm::vec4(camUp, 0.0f);
                    billboardRot[2] = glm::vec4(camFwd, 0.0f);

                    for (const WorldIconEntry &icon : icons)
                    {
                        Ref<Texture> tex = GetWorldIconTexture(icon.kind);
                        if (!tex || !tex->GetHandle())
                            continue;
                        const uint32_t objId = static_cast<uint32_t>(static_cast<uint64_t>(icon.uuid));
                        const float sz = icon.selected ? icon.worldSize * 1.18f : icon.worldSize;
                        const glm::mat4 worldMat = glm::translate(glm::mat4(1.0f), icon.worldPos)
                            * billboardRot
                            * glm::scale(glm::mat4(1.0f), glm::vec3(sz, sz, 1.0f));
                        glm::vec4 tint = icon.tintColor;
                        if (icon.selected)
                            tint = glm::vec4(glm::mix(glm::vec3(tint), glm::vec3(1.0f, 0.78f, 0.2f), 0.55f), 1.0f);
                        // Keep RGB <= 0.95 so HDR bloom never blows out editor icons
                        tint.r = std::min(tint.r, 0.95f);
                        tint.g = std::min(tint.g, 0.95f);
                        tint.b = std::min(tint.b, 0.95f);
                        m_Renderer2D->DrawQuad(worldMat, tint, tex, glm::vec2(0.0f), glm::vec2(1.0f), glm::vec2(1.0f), objId);
                    }
                }
            }

            m_Renderer2D->Flush(framebuffer, frameContext->cameraBuffer);
            // m_Renderer2D->BuildPreRenderCache();
            m_Has2DPreRenderCache = true;
            m_Renderer2D->End();
        }

        if (!m_SelectedEntities.empty() && !m_FramePacket.isGameCamera && selectionFramebuffer)
        {
            RenderSelectedEntitiesIDOverlay(cmd, camera, frameContext, selectionFramebuffer, uploadedMaterialsThisPass);
        }
    }


    Ref<GraphicsPipeline> SceneRenderer::GetOrCreateMeshPSO(
        std::unordered_map<FramebufferKey, Ref<GraphicsPipeline>, FramebufferKeyHash> &cache,
        RenderTarget *framebuffer,
        nri::FillMode fillMode,
        nri::CullMode cullMode,
        const char *vertexShaderPath,
        const char *pixelShaderPath,
        EBindingLayout meshLayout,
        bool transparent,
        bool depthWrite)
    {
        if (!framebuffer)
            return nullptr;

        auto key = MakeFramebufferKey(framebuffer, fillMode, cullMode);
        auto it = cache.find(key);
        if (it != cache.end())
        {
            return it->second;
        }

        const bool hasDepthAttachment = framebuffer->HasDepthAttachment();

        GraphicsPipelineParams params;
        params.enableBlend = transparent;
        params.enableDepthTest = hasDepthAttachment;
        params.enableDepthStencil = false;
        params.fillMode = fillMode;
        params.cullMode = cullMode;
        params.depthFunc = nri::CompareOp::LESS_EQUAL;

        if (transparent)
        {
            params.srcBlend = nri::BlendFactor::SRC_ALPHA;
            params.destBlend = nri::BlendFactor::ONE_MINUS_SRC_ALPHA;
            params.srcBlendAlpha = nri::BlendFactor::ONE;
            params.destBlendAlpha = nri::BlendFactor::ONE_MINUS_SRC_ALPHA;
            params.enableDepthWrite = false;
        }
        else
        {
            params.enableDepthWrite = hasDepthAttachment && depthWrite;
        }

        Ref<Shader> vertexShader = Shader::Create(vertexShaderPath, UMBRA_SHADER_TYPE_VERTEX, false);
        Ref<Shader> pixelShader = Shader::Create(pixelShaderPath, UMBRA_SHADER_TYPE_PIXEL, false);

        auto gp = GraphicsPipeline::Create("Mesh Pipeline");
        gp->SetShaders({ vertexShader, pixelShader })
            .AddBindingLayout(Renderer::GetBindingLayout(meshLayout))
            .AddBindingLayout(Renderer::GetBindingLayout(EBindingLayout::MATERIAL))
            .AddBindingLayout(BindlessSystem::GetBindingLayout())
            .Build(framebuffer, params);

        cache.emplace(key, gp);
        return gp;
    }


    Ref<GraphicsPipeline> SceneRenderer::GetAnimatedPSO(RenderTarget *framebuffer, nri::FillMode fillMode, nri::CullMode cullMode, bool masked)
    {
        auto &cache = masked
            ? (m_ColorPassDepthReadOnly ? m_AnimatedMaskedReadOnlyDepthPSOCache : m_AnimatedMaskedPSOCache)
            : (m_ColorPassDepthReadOnly ? m_AnimatedReadOnlyDepthPSOCache : m_AnimatedPSOCache);
        const char *ps = masked ? "resources/shaders/mesh_anim.pixel.hlsl" : "resources/shaders/mesh_anim_opaque.pixel.hlsl";
        return GetOrCreateMeshPSO(cache, framebuffer, fillMode, cullMode,
            "resources/shaders/mesh_anim.vertex.hlsl", ps,
            EBindingLayout::MESH_ANIM, false, !m_ColorPassDepthReadOnly);
    }

    Ref<GraphicsPipeline> SceneRenderer::GetAnimatedTransparentPSO(RenderTarget *framebuffer, nri::FillMode fillMode, nri::CullMode cullMode)
    {
        return GetOrCreateMeshPSO(m_TransparentAnimatedPSOCache, framebuffer, fillMode, cullMode,
            "resources/shaders/mesh_anim.vertex.hlsl", "resources/shaders/mesh_anim.pixel.hlsl",
            EBindingLayout::MESH_ANIM, true);
    }

    Ref<GraphicsPipeline> SceneRenderer::GetStaticPSO(RenderTarget *framebuffer, nri::FillMode fillMode, nri::CullMode cullMode, bool masked)
    {
        auto &cache = masked
            ? (m_ColorPassDepthReadOnly ? m_StaticMaskedReadOnlyDepthPSOCache : m_StaticMaskedPSOCache)
            : (m_ColorPassDepthReadOnly ? m_StaticReadOnlyDepthPSOCache : m_StaticPSOCache);
        const char *ps = masked ? "resources/shaders/mesh_static.pixel.hlsl" : "resources/shaders/mesh_static_opaque.pixel.hlsl";
        return GetOrCreateMeshPSO(cache, framebuffer, fillMode, cullMode,
            "resources/shaders/mesh_static.vertex.hlsl", ps,
            EBindingLayout::MESH_STATIC, false, !m_ColorPassDepthReadOnly);
    }

    Ref<GraphicsPipeline> SceneRenderer::GetStaticTransparentPSO(RenderTarget *framebuffer, nri::FillMode fillMode, nri::CullMode cullMode)
    {
        return GetOrCreateMeshPSO(m_TransparentStaticPSOCache, framebuffer, fillMode, cullMode,
            "resources/shaders/mesh_static.vertex.hlsl", "resources/shaders/mesh_static.pixel.hlsl",
            EBindingLayout::MESH_STATIC, true);
    }

    Ref<GraphicsPipeline> SceneRenderer::GetTerrainPSO(RenderTarget *framebuffer, nri::FillMode fillMode, nri::CullMode cullMode)
    {
        auto &cache = m_ColorPassDepthReadOnly ? m_TerrainReadOnlyDepthPSOCache : m_TerrainPSOCache;
        return GetOrCreateMeshPSO(cache, framebuffer, fillMode, cullMode,
            "resources/shaders/mesh_static.vertex.hlsl", "resources/shaders/terrain_opaque.pixel.hlsl",
            EBindingLayout::MESH_STATIC, false, !m_ColorPassDepthReadOnly);
    }


    bool SceneRenderer::FlushBatches(BatchBuilder &builder, nri::CommandBuffer *cmd, FrameContext *frameContext,
        RenderTarget *framebuffer, bool clearColor, bool clearDepth, bool sortFrontToBack, bool updateDrawStatistics, bool keepRenderingOpen)
    {
        if (builder.IsEmpty() || !cmd || !frameContext || !framebuffer)
            return false;

        builder.Finalize(sortFrontToBack);
        const auto &batches = builder.GetBatches();
        std::vector<uint32_t> allObjectIndices;
        std::vector<uint32_t> baseOffsets;
        baseOffsets.reserve(batches.size());
        for (const DrawBatch &batch : batches)
        {
            baseOffsets.push_back(static_cast<uint32_t>(allObjectIndices.size()));
            allObjectIndices.insert(allObjectIndices.end(), batch.objectIndices.begin(), batch.objectIndices.end());
        }
        if (allObjectIndices.empty())
            return false;

        const uint32_t globalBase = frameContext->instanceIndexAllocator.Allocate(cmd, allObjectIndices.data(),
            static_cast<uint32_t>(allObjectIndices.size()));
        const bool startedRendering = !framebuffer->IsRendering();
        if (startedRendering)
            framebuffer->BeginRendering(cmd, clearColor, clearDepth);

        const auto &nri = DeviceManager::GetInstance()->GetCoreInterface();
        nri::PipelineLayout *lastLayout = nullptr;
        nri::Pipeline *lastPipeline = nullptr;
        nri::DescriptorSet *lastSet0 = nullptr;
        nri::DescriptorSet *lastSet1 = nullptr;
        bool boundSet2 = false;
        nri::Buffer *lastVB = nullptr;
        uint32_t lastStride = 0;
        nri::Buffer *lastIB = nullptr;
        nri::DescriptorSet *bindlessSet = BindlessSystem::GetDescriptorSet();

        for (size_t i = 0; i < batches.size(); ++i)
        {
            const DrawBatch &batch = batches[i];
            if (!batch.meshBindingSet || !batch.materialBindingSet || !batch.vertexBuffer || !batch.indexBuffer
                || !batch.pipeline || !batch.pipeline->GetHandle())
                continue;

            nri::PipelineLayout *layout = batch.pipeline->GetPipelineLayout();
            if (layout != lastLayout)
            {
                nri.CmdSetPipelineLayout(*cmd, nri::BindPoint::GRAPHICS, *layout);
                lastLayout = layout;
                lastSet0 = nullptr;
                lastSet1 = nullptr;
                boundSet2 = false;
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
            if (batch.materialBindingSet->GetHandle() != lastSet1)
            {
                nri::SetDescriptorSetDesc set1 = { 1, batch.materialBindingSet->GetHandle(), nri::BindPoint::GRAPHICS };
                nri.CmdSetDescriptorSet(*cmd, set1);
                lastSet1 = batch.materialBindingSet->GetHandle();
            }
            if (!boundSet2)
            {
                nri::SetDescriptorSetDesc set2 = { 2, bindlessSet, nri::BindPoint::GRAPHICS };
                nri.CmdSetDescriptorSet(*cmd, set2);
                boundSet2 = true;
            }

            const uint32_t stride = batch.vertexStride ? batch.vertexStride : sizeof(VertexMeshStatic);
            if (batch.vertexBuffer != lastVB || stride != lastStride)
            {
                nri::VertexBufferDesc vbDesc = {};
                vbDesc.buffer = batch.vertexBuffer;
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

            const uint32_t base = globalBase + baseOffsets[i];
            nri::SetRootConstantsDesc root = {};
            root.rootConstantIndex = 0;
            root.data = &base;
            root.size = sizeof(base);
            root.bindPoint = nri::BindPoint::GRAPHICS;
            nri.CmdSetRootConstants(*cmd, root);

            nri::DrawIndexedDesc draw = {};
            draw.indexNum = batch.indexCount;
            draw.instanceNum = batch.GetInstanceCount();
            nri.CmdDrawIndexed(*cmd, draw);

            if (updateDrawStatistics)
            {
                Renderer::Stats.drawCallCount++;
                Renderer::Stats.indexCount3D += batch.indexCount * batch.GetInstanceCount();
            }
        }

        if (startedRendering && !keepRenderingOpen)
            framebuffer->EndRendering(cmd);

        return true;
    }

    // FlushOpaqueBatches - dispatch all opaque static mesh batches as instanced draws.
    // Each DrawBatch contains N instances sharing the same vertex buffer, index buffer,
    // material binding set, and PSO. The object indices are uploaded to the
    // InstanceIndexBuffer and referenced via push constant base offset.
    bool SceneRenderer::FlushOpaqueBatches(nri::CommandBuffer *cmd, FrameContext *frameContext, RenderTarget *framebuffer, bool clearColor, bool clearDepth, bool sortFrontToBack, bool keepRenderingOpen)
    {
        IGN_PROFILE_SCOPE("SceneRenderer::FlushOpaqueBatches");
        return FlushBatches(m_OpaqueBatchBuilder, cmd, frameContext, framebuffer, clearColor, clearDepth,
            sortFrontToBack, true, keepRenderingOpen);
    }

    bool SceneRenderer::FlushOpaqueBatchesIndirect(nri::CommandBuffer *cmd, ICamera *camera, FrameContext *frameContext, RenderTarget *framebuffer, bool clearColor, bool clearDepth, bool sortFrontToBack, bool keepRenderingOpen)
    {
        IGN_PROFILE_SCOPE("SceneRenderer::FlushOpaqueBatchesIndirect");
        if (m_OpaqueBatchBuilder.IsEmpty() || !cmd || !camera || !frameContext || !framebuffer || framebuffer->IsRendering() || !m_ActiveGPUCuller || !m_ActiveGPUCuller->IsSupported())
        {
            return FlushOpaqueBatches(cmd, frameContext, framebuffer, clearColor, clearDepth, sortFrontToBack, keepRenderingOpen);
        }

        m_OpaqueBatchBuilder.Finalize(sortFrontToBack);
        const auto &batches = m_OpaqueBatchBuilder.GetBatches();
        if (batches.empty())
            return false;

        std::vector<CullMeshInstanceGPU> instances;
        uint32_t runningBaseOffset = 0;
        for (uint32_t bIdx = 0; bIdx < static_cast<uint32_t>(batches.size()); ++bIdx)
        {
            const DrawBatch &batch = batches[bIdx];
            for (size_t k = 0; k < batch.objectIndices.size(); ++k)
            {
                CullMeshInstanceGPU inst;
                if (k < batch.instanceAABBs.size())
                {
                    inst.aabbMin = batch.instanceAABBs[k].min;
                    inst.aabbMax = batch.instanceAABBs[k].max;
                }
                else
                {
                    inst.aabbMin = glm::vec3(-1e6f);
                    inst.aabbMax = glm::vec3(1e6f);
                }
                inst.objectIndex = batch.objectIndices[k];
                inst.batchIndex = bIdx;
                inst.batchBaseOffset = runningBaseOffset;
                instances.push_back(inst);
            }
            runningBaseOffset += static_cast<uint32_t>(batch.objectIndices.size());
        }

        if (instances.empty())
            return false;

        const uint32_t frameSlot = static_cast<uint32_t>(frameContext->frameIndexInFlight % GPUCuller::kFramesInFlight);
        const Frustum frustum(camera);
        const glm::mat4 viewProj = camera->GetProjection() * camera->GetView();
        std::vector<uint32_t> batchBaseOffsets;
        const bool enableHiZ = (m_ActiveGPUCuller->GetHiZTexture() != nullptr);

        if (!m_ActiveGPUCuller->CullBatches(cmd, frameSlot, frustum, viewProj, batches, instances, enableHiZ, batchBaseOffsets))
        {
            return FlushOpaqueBatches(cmd, frameContext, framebuffer, clearColor, clearDepth, sortFrontToBack, keepRenderingOpen);
        }

        nri::Buffer *drawArgsBuffer = m_ActiveGPUCuller->GetDrawArgsBuffer(frameSlot);
        nri::Descriptor *culledIndicesSRV = m_ActiveGPUCuller->GetVisibleObjectIndicesSRV(frameSlot);
        if (!drawArgsBuffer || !culledIndicesSRV)
        {
            return FlushOpaqueBatches(cmd, frameContext, framebuffer, clearColor, clearDepth, sortFrontToBack, keepRenderingOpen);
        }

        BindingSetDesc setDesc;
        setDesc.AddItem(BindingSetItem::PushConstants(0, sizeof(uint32_t)));
        setDesc.AddItem(BindingSetItem::ConstantBuffer(1, frameContext->cameraBuffer.GetDescriptor()));
        setDesc.AddItem(BindingSetItem::StructuredBufferSRV(2, frameContext->objectBuffer.GetDescriptor()));
        setDesc.AddItem(BindingSetItem::StructuredBufferSRV(3, culledIndicesSRV));
        setDesc.AddItem(BindingSetItem::ConstantBuffer(4, frameContext->sceneBuffer.GetDescriptor()));
        setDesc.AddItem(BindingSetItem::ConstantBuffer(5, frameContext->csmBuffer.GetDescriptor()));
        setDesc.AddItem(BindingSetItem::ConstantBuffer(6, frameContext->pointLightBuffer.GetDescriptor()));
        setDesc.AddItem(BindingSetItem::ConstantBuffer(7, frameContext->spotLightBuffer.GetDescriptor()));
        setDesc.AddItem(BindingSetItem::ConstantBuffer(8, frameContext->giBuffer.GetDescriptor()));
        setDesc.AddItem(BindingSetItem::StructuredBufferSRV(9, frameContext->reflectionProbeBuffer.GetDescriptor()));

        Ref<BindingSet> indirectStaticSet = BindingCache::GetOrCreateBindingSet(
            setDesc, Renderer::GetPipelineLayout(EBindingLayout::MESH_STATIC), 0, "GPUCulled StaticMesh");
        if (!indirectStaticSet || !indirectStaticSet->GetHandle())
        {
            return FlushOpaqueBatches(cmd, frameContext, framebuffer, clearColor, clearDepth, sortFrontToBack, keepRenderingOpen);
        }

        framebuffer->BeginRendering(cmd, clearColor, clearDepth);

        const auto &nri = DeviceManager::GetInstance()->GetCoreInterface();
        nri::PipelineLayout *lastLayout = nullptr;
        nri::Pipeline *lastPipeline = nullptr;
        nri::DescriptorSet *lastSet0 = nullptr;
        nri::DescriptorSet *lastSet1 = nullptr;
        bool boundSet2 = false;
        nri::Buffer *lastVB = nullptr;
        uint32_t lastStride = 0;
        nri::Buffer *lastIB = nullptr;
        nri::DescriptorSet *bindlessSet = BindlessSystem::GetDescriptorSet();

        for (size_t i = 0; i < batches.size(); ++i)
        {
            const DrawBatch &batch = batches[i];
            if (!batch.meshBindingSet || !batch.materialBindingSet || !batch.vertexBuffer || !batch.indexBuffer
                || !batch.pipeline || !batch.pipeline->GetHandle())
                continue;

            nri::PipelineLayout *layout = batch.pipeline->GetPipelineLayout();
            if (layout != lastLayout)
            {
                nri.CmdSetPipelineLayout(*cmd, nri::BindPoint::GRAPHICS, *layout);
                lastLayout = layout;
                lastSet0 = nullptr;
                lastSet1 = nullptr;
                boundSet2 = false;
            }
            if (batch.pipeline->GetHandle() != lastPipeline)
            {
                nri.CmdSetPipeline(*cmd, *batch.pipeline->GetHandle());
                lastPipeline = batch.pipeline->GetHandle();
            }

            nri::DescriptorSet *set0Handle = (batch.meshBindingSet == frameContext->staticMeshBindingSet)
                ? indirectStaticSet->GetHandle()
                : batch.meshBindingSet->GetHandle();
            if (set0Handle != lastSet0)
            {
                nri::SetDescriptorSetDesc set0 = { 0, set0Handle, nri::BindPoint::GRAPHICS };
                nri.CmdSetDescriptorSet(*cmd, set0);
                lastSet0 = set0Handle;
            }
            if (batch.materialBindingSet->GetHandle() != lastSet1)
            {
                nri::SetDescriptorSetDesc set1 = { 1, batch.materialBindingSet->GetHandle(), nri::BindPoint::GRAPHICS };
                nri.CmdSetDescriptorSet(*cmd, set1);
                lastSet1 = batch.materialBindingSet->GetHandle();
            }
            if (!boundSet2)
            {
                nri::SetDescriptorSetDesc set2 = { 2, bindlessSet, nri::BindPoint::GRAPHICS };
                nri.CmdSetDescriptorSet(*cmd, set2);
                boundSet2 = true;
            }

            const uint32_t stride = batch.vertexStride ? batch.vertexStride : sizeof(VertexMeshStatic);
            if (batch.vertexBuffer != lastVB || stride != lastStride)
            {
                nri::VertexBufferDesc vbDesc = {};
                vbDesc.buffer = batch.vertexBuffer;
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

            const uint32_t base = batchBaseOffsets[i];
            nri::SetRootConstantsDesc root = {};
            root.rootConstantIndex = 0;
            root.data = &base;
            root.size = sizeof(base);
            root.bindPoint = nri::BindPoint::GRAPHICS;
            nri.CmdSetRootConstants(*cmd, root);

            const uint64_t argOffset = static_cast<uint64_t>(i) * sizeof(DrawIndexedIndirectCmd);
            nri.CmdDrawIndexedIndirect(*cmd, *drawArgsBuffer, argOffset, 1, sizeof(DrawIndexedIndirectCmd), nullptr, 0);

            Renderer::Stats.drawCallCount++;
            Renderer::Stats.indexCount3D += batch.indexCount * batch.GetInstanceCount();
        }

        if (!keepRenderingOpen)
            framebuffer->EndRendering(cmd);
        return true;
    }

    // ---------------------------------------------------------------------------
    // FlushShadowBatches - dispatch all CSM shadow batches as instanced draws.
    // Similar to FlushOpaqueBatches but uses the CSM framebuffer and no material
    // binding set (shadow pass only writes depth).
    // ---------------------------------------------------------------------------

    template<typename MeshT>
    void SceneRenderer::DrawMesh(nri::CommandBuffer *cmd, FrameContext *frameContext, RenderTarget *framebuffer,
        const Ref<MeshT> &mesh, const glm::mat4 &parentTransform, const glm::mat4 &normalMatrix, uint32_t objectID,
        const std::vector<glm::mat4> &boneTransforms,
        const std::vector<Mesh_GPUData> &cachedInstanceTransforms, ICamera *camera, Ref<GraphicsPipeline> opaquePSO,
        std::vector<TransparentDrawCall> &transparentDrawCalls, std::unordered_set<Material *> &uploadedMaterialsThisPass,
        entt::entity entity, const std::string &socketName, const std::vector<AssetHandle> *materialOverrides, uint32_t selectedLOD)
    {
        (void)opaquePSO;
        if (!framebuffer)
            return;

        constexpr bool isSkeletal = std::is_same_v<MeshT, SkeletalMesh>;

        static_assert(std::is_same_v<MeshT, StaticMesh> || std::is_same_v<MeshT, SkeletalMesh>,
            "DrawPreviewMeshImpl: MeshT must be StaticMesh or SkeletalMesh");

        const auto &instances = mesh->GetMeshInstances();
        for (const auto &meshInstance : instances)
        {
            auto &primitive = meshInstance->GetPrimitive();
            if (primitive && (!primitive->vertexBuffer || !primitive->indexBuffer))
            {
                primitive->WriteBuffer(framebuffer->IsRendering() ? nullptr : cmd);
            }
        }

        const bool startedRendering = !framebuffer->IsRendering();
        if (startedRendering)
            framebuffer->BeginRendering(cmd, false, false);

        const auto &nri = DeviceManager::GetInstance()->GetCoreInterface();

        for (size_t idx = 0; idx < instances.size(); ++idx)
        {
            auto &meshInstance = instances[idx];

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
                        const size_t ji = static_cast<size_t>(meshInstance->linkedJointIndex);
                        if (ji < boneTransforms.size())
                        {
                            meshTransform = boneTransforms[ji] * meshTransform;
                        }
                    }
                }

                gpuData.transformation = parentTransform * meshTransform;
                const glm::mat3 upper3(gpuData.transformation);
                const float det = glm::determinant(upper3);
                gpuData.normal = (std::abs(det) > 1e-8f)
                    ? glm::mat4(glm::transpose(glm::inverse(upper3)))
                    : normalMatrix;
            }

            gpuData.objectID = objectID;
            gpuData.ditherOpacity = (m_Scene && m_Scene->registry && entity != entt::null && m_Scene->registry->valid(entity))
                ? (m_Scene->registry->try_get<RenderingComponent>(entity) ? m_Scene->registry->get<RenderingComponent>(entity).cameraDitherOpacity : 1.0f)
                : 1.0f;

            const uint32_t PushConstant_ObjectIndex = GetOrAllocateObjectIndex(cmd, frameContext, gpuData,
                boneTransforms, isSkeletal, idx, entity, socketName);

            Ref<BindingSet> meshBindingSet = frameContext->staticMeshBindingSet;
            if constexpr (isSkeletal)
            {
                meshBindingSet = frameContext->animatedBindingSet;
            }

            auto &primitive = meshInstance->GetPrimitive();

            AssetHandle matHandle = meshInstance->GetMaterialAssetHandle();
            if (materialOverrides && idx < materialOverrides->size() && (*materialOverrides)[idx] != AssetHandle(0))
            {
                matHandle = (*materialOverrides)[idx];
            }
            Ref<Material> material = ResolveMeshMaterial(matHandle);

            const Ref<BindingSet> materialBindingSet = (material && material->GetBindingSet())
                ? material->GetBindingSet()
                : m_RuntimeMaterial->GetBindingSet();

            if (meshBindingSet && materialBindingSet && primitive && primitive->vertexBuffer && primitive->indexBuffer)
            {
                if (material)
                {
                    if (uploadedMaterialsThisPass.insert(material.get()).second)
                    {
                        material->UploadToGpu(cmd);
                    }
                }
                else
                {
                    if (uploadedMaterialsThisPass.insert(m_RuntimeMaterial.get()).second)
                    {
                        m_RuntimeMaterial->UploadToGpu(cmd);
                    }
                }

                MaterialType materialType = material ? material->GetType() : m_RuntimeMaterial->GetType();
                const Ref<IndexBuffer> lodIB = primitive->GetLODIndexBuffer(selectedLOD);
                const Ref<IndexBuffer> &activeIB = lodIB ? lodIB : primitive->indexBuffer;

                if (materialType == MaterialType::Transparent)
                {
                    TransparentDrawCall dc;
                    dc.meshBindingSet = meshBindingSet;
                    dc.materialBindingSet = materialBindingSet;
                    dc.vertexBuffer = primitive->vertexBuffer->GetHandle();
                    dc.indexBuffer = activeIB->GetHandle();
                    dc.indexCount = activeIB->GetCount();
                    dc.pushConstants_ObjectIndex = PushConstant_ObjectIndex;

                    AABB localAABB = meshInstance->localAABB;
                    AABB worldAABB = localAABB.Transform(gpuData.transformation);
                    glm::vec3 worldCenter = worldAABB.GetCenter();
                    dc.distanceToCamera = glm::dot(worldCenter - camera->position, camera->GetForwardDirection());

                    dc.isSkeletal = isSkeletal;
                    dc.gpuData = gpuData;
                    dc.meshInstance = meshInstance;
                    dc.cullMode = material ? material->GetCullMode() : (isSkeletal ? nri::CullMode::FRONT : nri::CullMode::NONE);
                    if constexpr (isSkeletal)
                    {
                        // Bones are indexed via pushConstants_ObjectIndex and GPU buffer allocator
                    }
                    transparentDrawCalls.push_back(dc);
                }
                else
                {
                    const bool masked = (materialType == MaterialType::Masked) || (gpuData.ditherOpacity < 0.99f);
                    auto meshPSO = isSkeletal
                        ? GetAnimatedPSO(framebuffer, sceneRenderSettings.fillMode, material ? material->GetCullMode() : nri::CullMode::FRONT, masked)
                        : GetStaticPSO(framebuffer, sceneRenderSettings.fillMode, material ? material->GetCullMode() : nri::CullMode::FRONT, masked);
                    if (!meshPSO || !meshPSO->GetHandle())
                        continue;

                    nri.CmdSetPipelineLayout(*cmd, nri::BindPoint::GRAPHICS, *meshPSO->GetPipelineLayout());
                    nri.CmdSetPipeline(*cmd, *meshPSO->GetHandle());

                    nri::SetDescriptorSetDesc set0 = { 0, meshBindingSet->GetHandle(), nri::BindPoint::GRAPHICS };
                    nri::SetDescriptorSetDesc set1 = { 1, materialBindingSet->GetHandle(), nri::BindPoint::GRAPHICS };
                    nri::SetDescriptorSetDesc set2 = { 2, BindlessSystem::GetDescriptorSet(), nri::BindPoint::GRAPHICS };
                    nri.CmdSetDescriptorSet(*cmd, set0);
                    nri.CmdSetDescriptorSet(*cmd, set1);
                    nri.CmdSetDescriptorSet(*cmd, set2);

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

                    Renderer::Stats.drawCallCount++;
                    Renderer::Stats.indexCount3D += idxCount;
                    Renderer::Stats.vertexCount3D += primitive->vertexBuffer->GetByteSize() / sizeof(float); // approx
                }
            }
        }

        if (startedRendering)
            framebuffer->EndRendering(cmd);
    }

    // Explicit template instantiations
    template void SceneRenderer::DrawMesh<StaticMesh>(
        nri::CommandBuffer *, FrameContext *, RenderTarget *, const Ref<StaticMesh> &, const glm::mat4 &, const glm::mat4 &, uint32_t,
        const std::vector<glm::mat4> &, const std::vector<Mesh_GPUData> &,
        ICamera *, Ref<GraphicsPipeline>, std::vector<TransparentDrawCall> &, std::unordered_set<Material *> &, entt::entity, const std::string &, const std::vector<AssetHandle> *, uint32_t);

    template void SceneRenderer::DrawMesh<SkeletalMesh>(
        nri::CommandBuffer *, FrameContext *, RenderTarget *, const Ref<SkeletalMesh> &, const glm::mat4 &, const glm::mat4 &, uint32_t,
        const std::vector<glm::mat4> &, const std::vector<Mesh_GPUData> &,
        ICamera *, Ref<GraphicsPipeline>, std::vector<TransparentDrawCall> &, std::unordered_set<Material *> &, entt::entity, const std::string &, const std::vector<AssetHandle> *, uint32_t);


}
