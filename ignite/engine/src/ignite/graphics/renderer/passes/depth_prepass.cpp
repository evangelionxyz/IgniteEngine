// Copyright (c) 2026 Evangelion Manuhutu

#include "ignite_pch.hpp"
#include "scene_renderer_internal.hpp"

namespace ignite
{
    Ref<GraphicsPipeline> SceneRenderer::GetOrCreateDepthPrepassPSO(
        std::unordered_map<FramebufferKey, Ref<GraphicsPipeline>, FramebufferKeyHash> &cache,
        RenderTarget *framebuffer, nri::CullMode cullMode, const char *vertexShaderPath, const char *pixelShaderPath, EBindingLayout meshLayout)
    {
        if (!framebuffer)
            return nullptr;

        const FramebufferKey key = MakeFramebufferKey(framebuffer, nri::FillMode::SOLID, cullMode);
        if (auto it = cache.find(key); it != cache.end())
            return it->second;

        GraphicsPipelineParams params;
        params.enableBlend = false;
        params.enableDepthTest = framebuffer->HasDepthAttachment();
        params.enableDepthWrite = framebuffer->HasDepthAttachment();
        params.enableDepthStencil = false;
        params.depthFunc = nri::CompareOp::LESS;
        params.fillMode = nri::FillMode::SOLID;
        params.cullMode = cullMode;
        params.vertexStrideOverride = static_cast<uint32_t>(meshLayout == EBindingLayout::MESH_ANIM ? sizeof(VertexMeshAnim) : sizeof(VertexMeshStatic));

        Ref<Shader> vertexShader = Shader::Create(vertexShaderPath, UMBRA_SHADER_TYPE_VERTEX, false);
        Ref<Shader> pixelShader = Shader::Create(pixelShaderPath, UMBRA_SHADER_TYPE_PIXEL, false);

        Ref<GraphicsPipeline> pipeline = GraphicsPipeline::Create("GI Depth Normal Prepass");
        pipeline->SetShaders({ vertexShader, pixelShader })
            .AddBindingLayout(Renderer::GetBindingLayout(meshLayout))
            .AddBindingLayout(Renderer::GetBindingLayout(EBindingLayout::MATERIAL))
            .AddBindingLayout(BindlessSystem::GetBindingLayout())
            .Build(framebuffer, params);

        cache.emplace(key, pipeline);
        return pipeline;
    }

    Ref<GraphicsPipeline> SceneRenderer::GetStaticDepthPrepassPSO(RenderTarget *framebuffer, nri::CullMode cullMode, bool masked)
    {
        auto &cache = masked ? m_StaticMaskedDepthPrepassPSOCache : m_StaticDepthPrepassPSOCache;
        const char *ps = masked ? "resources/shaders/depth_prepass.pixel.hlsl" : "resources/shaders/depth_prepass_opaque.pixel.hlsl";
        return GetOrCreateDepthPrepassPSO(cache, framebuffer, cullMode,
            "resources/shaders/depth_prepass.vertex.hlsl", ps, EBindingLayout::MESH_STATIC);
    }

    Ref<GraphicsPipeline> SceneRenderer::GetAnimatedDepthPrepassPSO(RenderTarget *framebuffer, nri::CullMode cullMode, bool masked)
    {
        auto &cache = masked ? m_AnimatedMaskedDepthPrepassPSOCache : m_AnimatedDepthPrepassPSOCache;
        const char *ps = masked ? "resources/shaders/depth_prepass.pixel.hlsl" : "resources/shaders/depth_prepass_opaque.pixel.hlsl";
        return GetOrCreateDepthPrepassPSO(cache, framebuffer, cullMode,
            "resources/shaders/depth_prepass_anim.vertex.hlsl", ps, EBindingLayout::MESH_ANIM);
    }


    void SceneRenderer::DepthPrepass(nri::CommandBuffer *cmd, ICamera *camera, FrameContext *frameContext, RenderTarget *depthPrepassFB, bool clearColor, bool clearDepth)
    {
        if (!cmd || !camera || !frameContext || !depthPrepassFB || !m_Scene || !m_Scene->registry)
            return;

        IGN_PROFILE_SCOPE("SceneRenderer::DepthPrepass");
        Frustum frustum(camera);
        std::unordered_set<Material *> uploadedMaterials;
        m_DepthPrepassBatchBuilder.Clear();

        if (m_RuntimeMaterial)
        {
            RetainAssetForCurrentCommandBuffer(m_RuntimeMaterial);
            m_RuntimeMaterial->UpdateBindingSet(GetEnvironmentMapColorTexture(), GetCascadedShadowMapDepthTexture());
        }

        if (!m_FramePacket.staticMeshes.empty() && !m_FramePacket.vgeomHandledAllStaticSubmeshes)
        {
            FramePacket::CullAABBsParallel(frustum, m_FramePacket.staticMeshAABBs, m_FramePacket.visibilityScratch);

            for (size_t cIdx = 0; cIdx < m_FramePacket.staticMeshes.size(); ++cIdx)
            {
                if (!m_FramePacket.visibilityScratch[cIdx])
                    continue;
                const StaticMeshPacketItem &item = m_FramePacket.staticMeshes[cIdx];
                if (!item.mesh || !item.component)
                    continue;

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
                        primitive->WriteBuffer(cmd);
                    if (!primitive->vertexBuffer || !primitive->indexBuffer)
                        continue;

                    if (item.instanceCount > 1 && (item.firstObjectIndexOffset + idx) < m_FramePacket.staticSubmeshAABBs.size())
                    {
                        if (!frustum.IsAABBVisible(m_FramePacket.staticSubmeshAABBs[item.firstObjectIndexOffset + idx]))
                            continue;
                    }

                    const AssetHandle matHandle = item.component->ResolveMaterialHandle(idx, meshInstance->GetMaterialAssetHandle());
                    Ref<Material> material = ResolveMeshMaterial(matHandle);
                    if (material && material->GetType() == MaterialType::Transparent)
                        continue;
                    if (material)
                    {
                        if (uploadedMaterials.insert(material.get()).second)
                            material->UploadToGpu(cmd);
                    }
                    else if (m_RuntimeMaterial)
                    {
                        if (uploadedMaterials.insert(m_RuntimeMaterial.get()).second)
                            m_RuntimeMaterial->UploadToGpu(cmd);
                    }

                    Ref<BindingSet> materialSet = material && material->GetBindingSet()
                        ? material->GetBindingSet() : (m_RuntimeMaterial ? m_RuntimeMaterial->GetBindingSet() : nullptr);
                    if (!materialSet || item.firstObjectIndexOffset + idx >= m_FramePacket.staticMeshObjectIndices.size())
                        continue;

                    const nri::CullMode cullMode = material ? material->GetCullMode() : nri::CullMode::FRONT;
                    const bool masked = material && material->GetType() == MaterialType::Masked;
                    const Ref<GraphicsPipeline> staticPSO = GetStaticDepthPrepassPSO(depthPrepassFB, cullMode, masked);
                    if (!staticPSO || !staticPSO->GetHandle())
                        continue;

                    const uint32_t objectIndex = m_FramePacket.staticMeshObjectIndices[item.firstObjectIndexOffset + idx];
                    const Ref<IndexBuffer> lodIB = primitive->GetLODIndexBuffer(item.selectedLOD);
                    const Ref<IndexBuffer> &activeIB = lodIB ? lodIB : primitive->indexBuffer;
                    const uint32_t lodIndexCount = activeIB->GetCount();
                    nri::Buffer *lodIBHandle = activeIB->GetHandle();

                    BatchKey key;
                    key.vertexBuffer = primitive->vertexBuffer->GetHandle();
                    key.indexBuffer = lodIBHandle;
                    key.meshBindingSet = frameContext->staticMeshBindingSet->GetHandle();
                    key.materialBindingSet = materialSet->GetHandle();
                    key.pipeline = staticPSO->GetHandle();
                    m_DepthPrepassBatchBuilder.Submit(key, *primitive->vertexBuffer, *activeIB,
                        frameContext->staticMeshBindingSet, materialSet, staticPSO,
                        lodIndexCount, objectIndex, sizeof(VertexMeshStatic));
                }
            }
        }

        if (!m_FramePacket.terrains.empty())
        {
            const Ref<GraphicsPipeline> terrainPSO = GetStaticDepthPrepassPSO(depthPrepassFB, nri::CullMode::FRONT);
            if (terrainPSO && terrainPSO->GetHandle())
            {
                for (const TerrainPacketItem &tItem : m_FramePacket.terrains)
                {
                    if (!tItem.component)
                        continue;
                    auto cacheIt = m_EntityObjectIndexCache.find(tItem.entity);
                    if (cacheIt == m_EntityObjectIndexCache.end() || cacheIt->second.empty())
                        continue;

                    Material *material = tItem.material;
                    if (material && uploadedMaterials.insert(material).second)
                        material->UploadToGpu(cmd);
                    if (material && !material->UpdateBindingSet(GetEnvironmentMapColorTexture(), GetCascadedShadowMapDepthTexture()))
                        continue;

                    const Ref<BindingSet> materialSet = (material && material->GetBindingSet())
                        ? material->GetBindingSet() : (m_RuntimeMaterial ? m_RuntimeMaterial->GetBindingSet() : nullptr);
                    if (!materialSet)
                        continue;

                    const bool terrainMasked = material && material->GetType() == MaterialType::Masked;
                    const Ref<GraphicsPipeline> chunkPSO = terrainMasked
                        ? GetStaticDepthPrepassPSO(depthPrepassFB, nri::CullMode::FRONT, true)
                        : terrainPSO;
                    if (!chunkPSO || !chunkPSO->GetHandle())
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
                            continue;
                        }

                        const uint32_t lod = chunkLods[idx];
                        const uint8_t coarseMask = TerrainRenderer::ComputeCoarseNeighborMask(
                            chunk.gridX, chunk.gridZ, tItem.component->chunkCount, chunkLods);
                        Ref<IndexBuffer> ib;
                        uint32_t idxCount = 0;
                        TerrainRenderer::GetOrBuildStitchedLODBuffer(cmd, *tItem.component, chunk, lod, coarseMask, ib, idxCount);
                        if (!ib || idxCount == 0u)
                            continue;

                        BatchKey key;
                        key.vertexBuffer = chunk.primitive->vertexBuffer->GetHandle();
                        key.indexBuffer = ib->GetHandle();
                        key.meshBindingSet = frameContext->staticMeshBindingSet->GetHandle();
                        key.materialBindingSet = materialSet->GetHandle();
                        key.pipeline = chunkPSO->GetHandle();
                        m_DepthPrepassBatchBuilder.Submit(key, *chunk.primitive->vertexBuffer, *ib,
                            frameContext->staticMeshBindingSet, materialSet, chunkPSO,
                            idxCount, objectIndex, sizeof(VertexMeshStatic));
                    }
                }
            }
        }

        // Keep ONE dynamic rendering pass across static, terrain, and skeletal depth-normal draws
        // to avoid mid-pass SHADER_RESOURCE barriers and depth decompression / LoadOp::LOAD stalls.
        depthPrepassFB->BeginRendering(cmd, clearColor, clearDepth);
        FlushBatches(m_DepthPrepassBatchBuilder, cmd, frameContext, depthPrepassFB, false, false);

        if (!m_FramePacket.skeletalMeshes.empty())
        {
            struct SkelPrepassDraw
            {
                Ref<GraphicsPipeline> pso;
                Ref<BindingSet> materialSet;
                nri::Buffer *vb = nullptr;
                nri::Buffer *ib = nullptr;
                uint32_t indexCount = 0;
                uint32_t objectIndex = 0;
            };
            std::vector<SkelPrepassDraw> skelDraws;

            m_FramePacket.visibilityScratch.resize(m_FramePacket.skeletalMeshes.size());
            frustum.IsAABBVisibleBatch(m_FramePacket.skeletalMeshAABBs.data(), m_FramePacket.skeletalMeshes.size(),
                m_FramePacket.visibilityScratch.data());

            for (size_t cIdx = 0; cIdx < m_FramePacket.skeletalMeshes.size(); ++cIdx)
            {
                if (!m_FramePacket.visibilityScratch[cIdx])
                    continue;
                const SkeletalMeshPacketItem &item = m_FramePacket.skeletalMeshes[cIdx];
                if (!item.mesh || !item.component)
                    continue;
                Ref<SkeletalMesh> mesh = ResolveAsset<SkeletalMesh>(item.component->handle);
                if (!mesh)
                    continue;

                const auto objectIt = m_EntityObjectIndexCache.find(item.entity);
                if (objectIt == m_EntityObjectIndexCache.end())
                    continue;

                const auto &instances = mesh->GetMeshInstances();
                // SkeletalMeshPacketItem has one cached object index per mesh instance;
                // unlike static packets it does not carry a separate instanceCount.
                for (size_t idx = 0; idx < instances.size() && idx < objectIt->second.size(); ++idx)
                {
                    auto &primitive = instances[idx]->GetPrimitive();
                    if (!primitive || !primitive->vertexBuffer || !primitive->indexBuffer)
                        continue;

                    const AssetHandle matHandle = item.component->ResolveMaterialHandle(idx, instances[idx]->GetMaterialAssetHandle());
                    Ref<Material> material = ResolveMeshMaterial(matHandle);
                    if (material && material->GetType() == MaterialType::Transparent)
                        continue;
                    if (material)
                    {
                        if (uploadedMaterials.insert(material.get()).second)
                            material->UploadToGpu(cmd);
                    }
                    else if (m_RuntimeMaterial)
                    {
                        if (uploadedMaterials.insert(m_RuntimeMaterial.get()).second)
                            m_RuntimeMaterial->UploadToGpu(cmd);
                    }
                    Ref<BindingSet> materialSet = material && material->GetBindingSet()
                        ? material->GetBindingSet() : (m_RuntimeMaterial ? m_RuntimeMaterial->GetBindingSet() : nullptr);
                    if (!materialSet)
                        continue;

                    const nri::CullMode cullMode = material ? material->GetCullMode() : nri::CullMode::FRONT;
                    const bool masked = material && material->GetType() == MaterialType::Masked;
                    const Ref<GraphicsPipeline> animatedPSO = GetAnimatedDepthPrepassPSO(depthPrepassFB, cullMode, masked);
                    if (!animatedPSO || !animatedPSO->GetHandle())
                        continue;

                    const Ref<IndexBuffer> lodIB = primitive->GetLODIndexBuffer(item.selectedLOD);
                    const Ref<IndexBuffer> &activeIB = lodIB ? lodIB : primitive->indexBuffer;

                    SkelPrepassDraw drawCall;
                    drawCall.pso = animatedPSO;
                    drawCall.materialSet = materialSet;
                    drawCall.vb = primitive->vertexBuffer->GetHandle();
                    drawCall.ib = activeIB->GetHandle();
                    drawCall.indexCount = activeIB->GetCount();
                    drawCall.objectIndex = objectIt->second[idx];
                    skelDraws.push_back(std::move(drawCall));
                }
            }

            if (!skelDraws.empty())
            {
                const auto &nri = DeviceManager::GetInstance()->GetCoreInterface();
                nri::PipelineLayout *lastLayout = nullptr;
                nri::Pipeline *lastPipeline = nullptr;
                nri::DescriptorSet *lastSet1 = nullptr;
                nri::Buffer *lastVB = nullptr;
                nri::Buffer *lastIB = nullptr;
                nri::DescriptorSet *set0Handle = frameContext->animatedBindingSet->GetHandle();
                nri::DescriptorSet *bindlessSet = BindlessSystem::GetDescriptorSet();

                for (const SkelPrepassDraw &dc : skelDraws)
                {
                    nri::PipelineLayout *layout = dc.pso->GetPipelineLayout();
                    if (layout != lastLayout)
                    {
                        nri.CmdSetPipelineLayout(*cmd, nri::BindPoint::GRAPHICS, *layout);
                        lastLayout = layout;
                        nri::SetDescriptorSetDesc set0 = { 0, set0Handle, nri::BindPoint::GRAPHICS };
                        nri::SetDescriptorSetDesc set2 = { 2, bindlessSet, nri::BindPoint::GRAPHICS };
                        nri.CmdSetDescriptorSet(*cmd, set0);
                        nri.CmdSetDescriptorSet(*cmd, set2);
                        lastSet1 = nullptr;
                    }
                    if (dc.pso->GetHandle() != lastPipeline)
                    {
                        nri.CmdSetPipeline(*cmd, *dc.pso->GetHandle());
                        lastPipeline = dc.pso->GetHandle();
                    }
                    if (dc.materialSet->GetHandle() != lastSet1)
                    {
                        nri::SetDescriptorSetDesc set1 = { 1, dc.materialSet->GetHandle(), nri::BindPoint::GRAPHICS };
                        nri.CmdSetDescriptorSet(*cmd, set1);
                        lastSet1 = dc.materialSet->GetHandle();
                    }
                    if (dc.vb != lastVB)
                    {
                        nri::VertexBufferDesc vbDesc = {};
                        vbDesc.buffer = dc.vb;
                        vbDesc.stride = sizeof(VertexMeshAnim);
                        nri.CmdSetVertexBuffers(*cmd, 0, &vbDesc, 1);
                        lastVB = dc.vb;
                    }
                    if (dc.ib != lastIB)
                    {
                        nri.CmdSetIndexBuffer(*cmd, *dc.ib, 0, nri::IndexType::UINT32);
                        lastIB = dc.ib;
                    }

                    nri::SetRootConstantsDesc root = {};
                    root.rootConstantIndex = 0;
                    root.data = &dc.objectIndex;
                    root.size = sizeof(dc.objectIndex);
                    root.bindPoint = nri::BindPoint::GRAPHICS;
                    nri.CmdSetRootConstants(*cmd, root);

                    nri::DrawIndexedDesc draw = {};
                    draw.indexNum = dc.indexCount;
                    draw.instanceNum = 1;
                    nri.CmdDrawIndexed(*cmd, draw);
                }
            }
        }

        if (depthPrepassFB->IsRendering())
        {
            depthPrepassFB->EndRendering(cmd);
        }
    }


}
