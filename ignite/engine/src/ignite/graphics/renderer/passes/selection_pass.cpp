// Copyright (c) 2026 Evangelion Manuhutu

#include "ignite_pch.hpp"
#include "scene_renderer_internal.hpp"

namespace ignite
{
    bool SceneRenderer::IsEntitySelected(entt::entity e) const
    {
        if (!m_Scene || !m_Scene->registry || !m_Scene->registry->valid(e))
            return false;
        const auto *id = m_Scene->registry->try_get<IDComponent>(e);
        if (!id)
            return false;
        const uint32_t objectID = static_cast<uint32_t>(static_cast<uint64_t>(id->uuid));
        return std::ranges::find(m_SelectedEntities, objectID) != m_SelectedEntities.end();
    }

    bool SceneRenderer::HasSelectedGIEntity() const
    {
        if (!m_Scene || !m_Scene->registry)
            return false;
        for (entt::entity e : m_Scene->registry->view<IDComponent>())
        {
            if (IsEntitySelected(e) && (m_Scene->registry->all_of<IrradianceVolumeComponent>(e)
                || m_Scene->registry->all_of<ReflectionProbeComponent>(e)))
                return true;
        }
        return false;
    }


    Ref<GraphicsPipeline> SceneRenderer::GetOrCreateSelectMeshPSO(
        std::unordered_map<FramebufferKey, Ref<GraphicsPipeline>, FramebufferKeyHash> &cache,
        RenderTarget *framebuffer, nri::FillMode fillMode,
        const char *vertexShaderPath, const char *pixelShaderPath,
        EBindingLayout meshLayout)
    {
        if (!framebuffer)
            return nullptr;

        auto key = MakeFramebufferKey(framebuffer, fillMode);
        auto it = cache.find(key);
        if (it != cache.end())
        {
            return it->second;
        }

        GraphicsPipelineParams params;
        params.enableBlend = false;
        params.enableDepthTest = false;
        params.enableDepthWrite = false;
        params.enableDepthStencil = false;
        params.fillMode = fillMode;
        params.depthFunc = nri::CompareOp::ALWAYS;
        params.cullMode = nri::CullMode::FRONT;
        params.colorWriteMask[0] = nri::ColorWriteBits::NONE;

        Ref<Shader> vertexShader = Shader::Create(vertexShaderPath, UMBRA_SHADER_TYPE_VERTEX, false);
        Ref<Shader> pixelShader = Shader::Create(pixelShaderPath, UMBRA_SHADER_TYPE_PIXEL, false);

        auto gp = GraphicsPipeline::Create("Mesh Select Pipeline");
        gp->SetShaders({ vertexShader, pixelShader })
            .AddBindingLayout(Renderer::GetBindingLayout(meshLayout))
            .AddBindingLayout(Renderer::GetBindingLayout(EBindingLayout::MATERIAL))
            .AddBindingLayout(BindlessSystem::GetBindingLayout())
            .Build(framebuffer, params);

        cache.emplace(key, gp);
        return gp;
    }

    Ref<GraphicsPipeline> SceneRenderer::GetStaticSelectPSO(RenderTarget *framebuffer, nri::FillMode fillMode)
    {
        return GetOrCreateSelectMeshPSO(m_SelectStaticPSOCache, framebuffer, fillMode,
            "resources/shaders/mesh_static.vertex.hlsl", "resources/shaders/mesh_static.pixel.hlsl",
            EBindingLayout::MESH_STATIC);
    }

    Ref<GraphicsPipeline> SceneRenderer::GetAnimatedSelectPSO(RenderTarget *framebuffer, nri::FillMode fillMode)
    {
        return GetOrCreateSelectMeshPSO(m_SelectAnimatedPSOCache, framebuffer, fillMode,
            "resources/shaders/mesh_anim.vertex.hlsl", "resources/shaders/mesh_anim.pixel.hlsl",
            EBindingLayout::MESH_ANIM);
    }

    void SceneRenderer::RenderSelectedEntitiesIDOverlay(nri::CommandBuffer *cmd, ICamera *camera, FrameContext *frameContext, RenderTarget *framebuffer, std::unordered_set<Material *> &uploadedMaterialsThisPass)
    {
        if (m_SelectedEntities.empty() || !m_Scene || !framebuffer)
            return;

        IGN_PROFILE_FUNCTION();

        auto staticSelectPSO = GetStaticSelectPSO(framebuffer, sceneRenderSettings.fillMode);
        auto animatedSelectPSO = GetAnimatedSelectPSO(framebuffer, sceneRenderSettings.fillMode);

        const auto &nri = DeviceManager::GetInstance()->GetCoreInterface();
        const bool startedRendering = !framebuffer->IsRendering();
        if (startedRendering)
        {
            // Ensure selected static meshes have GPU VB/IB uploaded before opening the render pass
            auto preStaticView = m_Scene->registry->view<TransformComponent, RenderingComponent, StaticMeshComponent>();
            for (entt::entity e : preStaticView)
            {
                const uint32_t objectID = static_cast<uint32_t>(static_cast<uint64_t>(m_Scene->registry->get<IDComponent>(e).uuid));
                if (std::ranges::find(m_SelectedEntities, objectID) == m_SelectedEntities.end())
                    continue;
                const auto &[tr, rc, smc] = preStaticView.get<TransformComponent, RenderingComponent, StaticMeshComponent>(e);
                if (!rc.visible || smc.handle == AssetHandle(0))
                    continue;
                if (auto staticMesh = ResolveAsset<StaticMesh>(smc.handle))
                {
                    for (auto &meshInstance : staticMesh->GetMeshInstances())
                    {
                        if (auto &primitive = meshInstance->GetPrimitive(); primitive && (!primitive->vertexBuffer || !primitive->indexBuffer))
                            primitive->WriteBuffer(cmd);
                    }
                }
            }

            framebuffer->SetClearColorAttachmentFloat(glm::vec4(0.0f), 0);
            if (framebuffer->GetColorAttachmentCount() > 1)
                framebuffer->SetClearColorAttachmentUint(0xFFFFFFFFu, 1);
            framebuffer->BeginRendering(cmd, true, false);
        }

        // 1. Draw selected static meshes
        auto staticMeshView = m_Scene->registry->view<TransformComponent, RenderingComponent, StaticMeshComponent>();
        for (entt::entity e : staticMeshView)
        {
            const uint32_t objectID = static_cast<uint32_t>(static_cast<uint64_t>(m_Scene->registry->get<IDComponent>(e).uuid));
            if (std::ranges::find(m_SelectedEntities, objectID) == m_SelectedEntities.end())
                continue;

            const auto &[tr, rc, smc] = staticMeshView.get<TransformComponent, RenderingComponent, StaticMeshComponent>(e);
            if (!rc.visible || smc.handle == AssetHandle(0))
                continue;

            auto staticMesh = ResolveAsset<StaticMesh>(smc.handle);
            if (!staticMesh)
                continue;

            auto cacheIt = m_EntityObjectIndexCache.find(e);
            if (cacheIt == m_EntityObjectIndexCache.end())
                continue;

            const auto &instances = staticMesh->GetMeshInstances();
            for (size_t idx = 0; idx < instances.size(); ++idx)
            {
                if (idx >= cacheIt->second.size())
                    break;

                auto &meshInstance = instances[idx];
                auto &primitive = meshInstance->GetPrimitive();
                if (!primitive || !primitive->vertexBuffer || !primitive->indexBuffer)
                    continue;

                const uint32_t objectIndex = cacheIt->second[idx];

                // Pre-allocate instance index BEFORE setting graphics state to avoid buffer write inside render pass
                uint32_t baseOffset = frameContext->instanceIndexAllocator.Allocate(cmd, &objectIndex, 1);

                const AssetHandle matHandle = smc.ResolveMaterialHandle(idx, meshInstance->GetMaterialAssetHandle());
                Ref<Material> material = ResolveMeshMaterial(matHandle);
                if (material && uploadedMaterialsThisPass.insert(material.get()).second)
                {
                    material->UploadToGpu(cmd);
                }

                const Ref<BindingSet> materialBindingSet = (material && material->GetBindingSet())
                    ? material->GetBindingSet()
                    : m_RuntimeMaterial->GetBindingSet();

                if (!materialBindingSet || !staticSelectPSO || !staticSelectPSO->GetHandle())
                    continue;

                nri.CmdSetPipelineLayout(*cmd, nri::BindPoint::GRAPHICS, *staticSelectPSO->GetPipelineLayout());
                nri.CmdSetPipeline(*cmd, *staticSelectPSO->GetHandle());

                nri::SetDescriptorSetDesc set0 = { 0, frameContext->staticMeshBindingSet->GetHandle(), nri::BindPoint::GRAPHICS };
                nri::SetDescriptorSetDesc set1 = { 1, materialBindingSet->GetHandle(), nri::BindPoint::GRAPHICS };
                nri::SetDescriptorSetDesc set2 = { 2, BindlessSystem::GetDescriptorSet(), nri::BindPoint::GRAPHICS };
                nri.CmdSetDescriptorSet(*cmd, set0);
                nri.CmdSetDescriptorSet(*cmd, set1);
                nri.CmdSetDescriptorSet(*cmd, set2);

                nri::VertexBufferDesc vbDesc = {};
                vbDesc.buffer = primitive->vertexBuffer->GetHandle();
                vbDesc.offset = 0;
                vbDesc.stride = sizeof(VertexMeshStatic);
                nri.CmdSetVertexBuffers(*cmd, 0, &vbDesc, 1);
                nri.CmdSetIndexBuffer(*cmd, *primitive->indexBuffer->GetHandle(), 0, nri::IndexType::UINT32);

                nri::SetRootConstantsDesc rootConstDesc = {};
                rootConstDesc.rootConstantIndex = 0;
                rootConstDesc.data = &baseOffset;
                rootConstDesc.size = sizeof(baseOffset);
                rootConstDesc.offset = 0;
                rootConstDesc.bindPoint = nri::BindPoint::GRAPHICS;
                nri.CmdSetRootConstants(*cmd, rootConstDesc);

                nri::DrawIndexedDesc drawDesc = {};
                drawDesc.indexNum = primitive->indexBuffer->GetCount();
                drawDesc.instanceNum = 1;
                nri.CmdDrawIndexed(*cmd, drawDesc);
            }
        }

        // 2. Draw selected skeletal meshes
        auto skelMeshView = m_Scene->registry->view<TransformComponent, RenderingComponent, SkeletalMeshComponent>();
        for (entt::entity e : skelMeshView)
        {
            const uint32_t objectID = static_cast<uint32_t>(static_cast<uint64_t>(m_Scene->registry->get<IDComponent>(e).uuid));
            if (std::ranges::find(m_SelectedEntities, objectID) == m_SelectedEntities.end())
                continue;

            const auto &[tr, rc, smc] = skelMeshView.get<TransformComponent, RenderingComponent, SkeletalMeshComponent>(e);
            if (!rc.visible || smc.handle == AssetHandle(0))
                continue;

            auto skeletalMesh = ResolveAsset<SkeletalMesh>(smc.handle);
            if (!skeletalMesh)
                continue;

            auto cacheIt = m_EntityObjectIndexCache.find(e);
            if (cacheIt == m_EntityObjectIndexCache.end())
                continue;

            const auto &instances = skeletalMesh->GetMeshInstances();
            for (size_t idx = 0; idx < instances.size(); ++idx)
            {
                if (idx >= cacheIt->second.size())
                    break;

                auto &meshInstance = instances[idx];
                auto &primitive = meshInstance->GetPrimitive();
                if (!primitive || !primitive->vertexBuffer || !primitive->indexBuffer)
                    continue;

                const uint32_t objectIndex = cacheIt->second[idx];

                const AssetHandle matHandle = smc.ResolveMaterialHandle(idx, meshInstance->GetMaterialAssetHandle());
                Ref<Material> material = ResolveMeshMaterial(matHandle);
                if (material && uploadedMaterialsThisPass.insert(material.get()).second)
                {
                    material->UploadToGpu(cmd);
                }

                const Ref<BindingSet> materialBindingSet = (material && material->GetBindingSet())
                    ? material->GetBindingSet()
                    : m_RuntimeMaterial->GetBindingSet();

                if (!materialBindingSet || !animatedSelectPSO || !animatedSelectPSO->GetHandle())
                    continue;

                nri.CmdSetPipelineLayout(*cmd, nri::BindPoint::GRAPHICS, *animatedSelectPSO->GetPipelineLayout());
                nri.CmdSetPipeline(*cmd, *animatedSelectPSO->GetHandle());

                nri::SetDescriptorSetDesc set0 = { 0, frameContext->animatedBindingSet->GetHandle(), nri::BindPoint::GRAPHICS };
                nri::SetDescriptorSetDesc set1 = { 1, materialBindingSet->GetHandle(), nri::BindPoint::GRAPHICS };
                nri::SetDescriptorSetDesc set2 = { 2, BindlessSystem::GetDescriptorSet(), nri::BindPoint::GRAPHICS };
                nri.CmdSetDescriptorSet(*cmd, set0);
                nri.CmdSetDescriptorSet(*cmd, set1);
                nri.CmdSetDescriptorSet(*cmd, set2);

                nri::VertexBufferDesc vbDesc = {};
                vbDesc.buffer = primitive->vertexBuffer->GetHandle();
                vbDesc.offset = 0;
                vbDesc.stride = sizeof(VertexMeshAnim);
                nri.CmdSetVertexBuffers(*cmd, 0, &vbDesc, 1);
                nri.CmdSetIndexBuffer(*cmd, *primitive->indexBuffer->GetHandle(), 0, nri::IndexType::UINT32);

                nri::SetRootConstantsDesc rootConstDesc = {};
                rootConstDesc.rootConstantIndex = 0;
                rootConstDesc.data = &objectIndex;
                rootConstDesc.size = sizeof(objectIndex);
                rootConstDesc.offset = 0;
                rootConstDesc.bindPoint = nri::BindPoint::GRAPHICS;
                nri.CmdSetRootConstants(*cmd, rootConstDesc);

                nri::DrawIndexedDesc drawDesc = {};
                drawDesc.indexNum = primitive->indexBuffer->GetCount();
                drawDesc.instanceNum = 1;
                nri.CmdDrawIndexed(*cmd, drawDesc);
            }

            // Socket attachments
            if (skeletalMesh && skeletalMesh->GetSkeletonHandle() != AssetHandle(0))
            {
                Ref<Skeleton> skeleton = ResolveAsset<Skeleton>(skeletalMesh->GetSkeletonHandle());
                if (skeleton)
                {
                    for (const auto &[socketName, attachedMeshHandle] : smc.socketAttachments)
                    {
                        if (attachedMeshHandle == AssetHandle(0))
                            continue;

                        auto attachedMeshAsset = ResolveAsset<Asset>(attachedMeshHandle);
                        if (!attachedMeshAsset)
                            continue;

                        auto attachedStaticMesh = std::dynamic_pointer_cast<StaticMesh>(attachedMeshAsset);
                        if (attachedStaticMesh)
                        {
                            auto socketCacheIt = m_SocketObjectIndexCache.find(std::make_pair(e, socketName));
                            if (socketCacheIt == m_SocketObjectIndexCache.end())
                                continue;

                            const auto &attachedInstances = attachedStaticMesh->GetMeshInstances();
                            for (size_t attIdx = 0; attIdx < attachedInstances.size(); ++attIdx)
                            {
                                if (attIdx >= socketCacheIt->second.size())
                                    break;

                                auto &meshInstance = attachedInstances[attIdx];
                                auto &primitive = meshInstance->GetPrimitive();
                                if (!primitive || !primitive->vertexBuffer || !primitive->indexBuffer)
                                    continue;

                                const uint32_t objectIndex = socketCacheIt->second[attIdx];
                                uint32_t baseOffset = frameContext->instanceIndexAllocator.Allocate(cmd, &objectIndex, 1);

                                Ref<Material> material = ResolveMeshMaterial(meshInstance->GetMaterialAssetHandle());
                                if (material && uploadedMaterialsThisPass.insert(material.get()).second)
                                {
                                    material->UploadToGpu(cmd);
                                }

                                const Ref<BindingSet> materialBindingSet = (material && material->GetBindingSet())
                                    ? material->GetBindingSet()
                                    : m_RuntimeMaterial->GetBindingSet();

                                if (!materialBindingSet || !staticSelectPSO || !staticSelectPSO->GetHandle())
                                    continue;

                                nri.CmdSetPipelineLayout(*cmd, nri::BindPoint::GRAPHICS, *staticSelectPSO->GetPipelineLayout());
                                nri.CmdSetPipeline(*cmd, *staticSelectPSO->GetHandle());

                                nri::SetDescriptorSetDesc set0 = { 0, frameContext->staticMeshBindingSet->GetHandle(), nri::BindPoint::GRAPHICS };
                                nri::SetDescriptorSetDesc set1 = { 1, materialBindingSet->GetHandle(), nri::BindPoint::GRAPHICS };
                                nri::SetDescriptorSetDesc set2 = { 2, BindlessSystem::GetDescriptorSet(), nri::BindPoint::GRAPHICS };
                                nri.CmdSetDescriptorSet(*cmd, set0);
                                nri.CmdSetDescriptorSet(*cmd, set1);
                                nri.CmdSetDescriptorSet(*cmd, set2);

                                nri::VertexBufferDesc vbDesc = {};
                                vbDesc.buffer = primitive->vertexBuffer->GetHandle();
                                vbDesc.offset = 0;
                                vbDesc.stride = sizeof(VertexMeshStatic);
                                nri.CmdSetVertexBuffers(*cmd, 0, &vbDesc, 1);
                                nri.CmdSetIndexBuffer(*cmd, *primitive->indexBuffer->GetHandle(), 0, nri::IndexType::UINT32);

                                nri::SetRootConstantsDesc rootConstDesc = {};
                                rootConstDesc.rootConstantIndex = 0;
                                rootConstDesc.data = &baseOffset;
                                rootConstDesc.size = sizeof(baseOffset);
                                rootConstDesc.offset = 0;
                                rootConstDesc.bindPoint = nri::BindPoint::GRAPHICS;
                                nri.CmdSetRootConstants(*cmd, rootConstDesc);

                                nri::DrawIndexedDesc drawDesc = {};
                                drawDesc.indexNum = primitive->indexBuffer->GetCount();
                                drawDesc.instanceNum = 1;
                                nri.CmdDrawIndexed(*cmd, drawDesc);
                            }
                        }
                    }
                }
            }
        }

        // 3. Draw selected terrain
        auto terrainView = m_Scene->registry->view<TransformComponent, RenderingComponent, TerrainComponent>();
        for (entt::entity e : terrainView)
        {
            const uint32_t objectID = static_cast<uint32_t>(static_cast<uint64_t>(m_Scene->registry->get<IDComponent>(e).uuid));
            if (std::ranges::find(m_SelectedEntities, objectID) == m_SelectedEntities.end())
                continue;

            const auto &[tr, rc, tc] = terrainView.get<TransformComponent, RenderingComponent, TerrainComponent>(e);
            if (!rc.visible)
                continue;

            auto cacheIt = m_EntityObjectIndexCache.find(e);
            if (cacheIt == m_EntityObjectIndexCache.end() || cacheIt->second.empty())
                continue;

            const uint32_t objectIndex = cacheIt->second[0];

            Ref<Material> material = ResolveAsset<Material>(tc.materialHandle);
            if (material && uploadedMaterialsThisPass.insert(material.get()).second)
            {
                material->UploadToGpu(cmd);
            }

            const Ref<BindingSet> materialBindingSet = (material && material->GetBindingSet())
                ? material->GetBindingSet()
                : m_RuntimeMaterial->GetBindingSet();

            if (!materialBindingSet || !staticSelectPSO || !staticSelectPSO->GetHandle())
                continue;

            for (size_t idx = 0; idx < tc.chunks.size(); ++idx)
            {
                auto &chunk = tc.chunks[idx];
                if (!chunk.primitive || !chunk.primitive->vertexBuffer || !chunk.primitive->indexBuffer)
                    continue;

                const uint32_t lod = std::min(chunk.activeLod, kMaxTerrainLods - 1u);
                const Ref<IndexBuffer> &ib = chunk.lodIndexBuffers[lod] ? chunk.lodIndexBuffers[lod] : chunk.primitive->indexBuffer;
                const uint32_t idxCount = chunk.lodIndexBuffers[lod] ? chunk.lodIndexCounts[lod] : chunk.primitive->indexBuffer->GetCount();

                uint32_t baseOffset = frameContext->instanceIndexAllocator.Allocate(cmd, &objectIndex, 1);

                nri.CmdSetPipelineLayout(*cmd, nri::BindPoint::GRAPHICS, *staticSelectPSO->GetPipelineLayout());
                nri.CmdSetPipeline(*cmd, *staticSelectPSO->GetHandle());

                nri::SetDescriptorSetDesc set0 = { 0, frameContext->staticMeshBindingSet->GetHandle(), nri::BindPoint::GRAPHICS };
                nri::SetDescriptorSetDesc set1 = { 1, materialBindingSet->GetHandle(), nri::BindPoint::GRAPHICS };
                nri::SetDescriptorSetDesc set2 = { 2, BindlessSystem::GetDescriptorSet(), nri::BindPoint::GRAPHICS };
                nri.CmdSetDescriptorSet(*cmd, set0);
                nri.CmdSetDescriptorSet(*cmd, set1);
                nri.CmdSetDescriptorSet(*cmd, set2);

                nri::VertexBufferDesc vbDesc = {};
                vbDesc.buffer = chunk.primitive->vertexBuffer->GetHandle();
                vbDesc.offset = 0;
                vbDesc.stride = sizeof(VertexMeshStatic);
                nri.CmdSetVertexBuffers(*cmd, 0, &vbDesc, 1);
                nri.CmdSetIndexBuffer(*cmd, *ib->GetHandle(), 0, nri::IndexType::UINT32);

                nri::SetRootConstantsDesc rootConstDesc = {};
                rootConstDesc.rootConstantIndex = 0;
                rootConstDesc.data = &baseOffset;
                rootConstDesc.size = sizeof(baseOffset);
                rootConstDesc.offset = 0;
                rootConstDesc.bindPoint = nri::BindPoint::GRAPHICS;
                nri.CmdSetRootConstants(*cmd, rootConstDesc);

                nri::DrawIndexedDesc drawDesc = {};
                drawDesc.indexNum = idxCount;
                drawDesc.instanceNum = 1;
                nri.CmdDrawIndexed(*cmd, drawDesc);
            }
        }

        if (startedRendering)
            framebuffer->EndRendering(cmd);

        // Particle Systems Pass (Selected outline mask)
        {
            auto particleView = m_Scene->registry->view<TransformComponent, RenderingComponent, ParticleSystemComponent>();
            for (entt::entity e : particleView)
            {
                const uint32_t objectID = static_cast<uint32_t>(static_cast<uint64_t>(m_Scene->registry->get<IDComponent>(e).uuid));
                if (std::ranges::find(m_SelectedEntities, objectID) == m_SelectedEntities.end())
                    continue;

                auto [tr, rc, pc] = particleView.get<TransformComponent, RenderingComponent, ParticleSystemComponent>(e);
                if (!rc.visible || !pc.isPlaying)
                    continue;

                if (pc.system)
                {
                    pc.system->Render(cmd, camera, framebuffer, pc.settings, objectID);
                }
            }
        }

        // 4. Draw selected 2D renderables (Circles, Quads/Sprites, Text)
        if (m_Renderer2D)
        {
            bool hasSelected2D = false;
            m_Renderer2D->Begin(cmd);

            auto circle2DView = m_Scene->registry->view<TransformComponent, RenderingComponent, Circle2DComponent>();
            for (entt::entity e : circle2DView)
            {
                const uint32_t objectID = static_cast<uint32_t>(static_cast<uint64_t>(m_Scene->registry->get<IDComponent>(e).uuid));
                if (std::ranges::find(m_SelectedEntities, objectID) == m_SelectedEntities.end())
                    continue;

                const auto &[tr, rc, circle] = m_Scene->registry->get<TransformComponent, RenderingComponent, Circle2DComponent>(e);
                if (!rc.visible)
                    continue;

                m_Renderer2D->DrawCircle(tr.world.GetMatrix(), circle.color, circle.thickness, circle.fade, objectID);
                hasSelected2D = true;
            }

            auto quad2DView = m_Scene->registry->view<TransformComponent, RenderingComponent, Sprite2DComponent>();
            for (entt::entity e : quad2DView)
            {
                const uint32_t objectID = static_cast<uint32_t>(static_cast<uint64_t>(m_Scene->registry->get<IDComponent>(e).uuid));
                if (std::ranges::find(m_SelectedEntities, objectID) == m_SelectedEntities.end())
                    continue;

                const auto &[tr, rc, sprite] = m_Scene->registry->get<TransformComponent, RenderingComponent, Sprite2DComponent>(e);
                if (!rc.visible)
                    continue;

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

                Ref<Material2D> mat2d = ResolveAsset<Material2D>(sprite.materialHandle);
                if (mat2d)
                {
                    Ref<Texture> texture = ResolveAsset<Texture>(mat2d->textureHandle);
                    m_Renderer2D->DrawQuad(tr.world.GetMatrix(), mat2d->data.baseColor,
                        mat2d->data.additiveColor, mat2d->data.type, texture, uv0, uv1,
                        mat2d->data.tilingFactor, objectID);
                }
                else
                {
                    Ref<Texture> texture = ResolveAsset<Texture>(sprite.handle);
                    m_Renderer2D->DrawQuad(tr.world.GetMatrix(), sprite.color,
                        texture, uv0, uv1, sprite.tilingFactor, objectID);
                }
                hasSelected2D = true;
            }

            auto textView = m_Scene->registry->view<TransformComponent, RenderingComponent, TextComponent>();
            for (entt::entity e : textView)
            {
                const uint32_t objectID = static_cast<uint32_t>(static_cast<uint64_t>(m_Scene->registry->get<IDComponent>(e).uuid));
                if (std::ranges::find(m_SelectedEntities, objectID) == m_SelectedEntities.end())
                    continue;

                const auto &[tr, rc, text] = m_Scene->registry->get<TransformComponent, RenderingComponent, TextComponent>(e);
                if (!rc.visible || text.screenSpace || text.text.empty())
                    continue;

                Ref<Font> font = text.fontHandle != AssetHandle(0) ? ResolveAsset<Font>(text.fontHandle) : Renderer::GetDefaultFont();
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

                m_Renderer2D->DrawString(text.text, font, textColor, tr.world.GetMatrix(), text.kerning, text.lineSpacing, objectID);
                hasSelected2D = true;
            }

            if (hasSelected2D)
            {
                m_Renderer2D->FlushSelect(framebuffer, frameContext->cameraBuffer);
            }
            m_Renderer2D->End();
        }
    }


    Ref<GraphicsPipeline> SceneRenderer::GetObjectIdResolvePSO(RenderTarget *framebuffer)
    {
        auto key = MakeFramebufferKey(framebuffer, nri::FillMode::SOLID, nri::CullMode::NONE);
        auto it = m_ObjectIdResolvePSOCache.find(key);
        if (it != m_ObjectIdResolvePSOCache.end())
            return it->second;

        BindingLayoutDesc layoutDesc = {};
        layoutDesc.SetVisibility(nri::StageBits::ALL);
        layoutDesc.AddItem(BindingLayoutItem::TextureSRV(0)); // MSAA object-ID texture

        GraphicsPipelineParams params;
        params.enableBlend = false;
        params.enableDepthWrite = false;
        params.enableDepthTest = false;
        params.enableDepthStencil = false;
        params.fillMode = nri::FillMode::SOLID;
        params.cullMode = nri::CullMode::NONE;

        Ref<Shader> vertexShader = Shader::Create("resources/shaders/fxaa.vertex.hlsl", UMBRA_SHADER_TYPE_VERTEX, false);
        Ref<Shader> pixelShader = Shader::Create("resources/shaders/object_id_resolve.pixel.hlsl", UMBRA_SHADER_TYPE_PIXEL, false);

        Ref<GraphicsPipeline> gp = GraphicsPipeline::Create("ObjectIdResolvePass");
        gp->SetShaders({ vertexShader, pixelShader })
            .AddBindingLayout(layoutDesc)
            .Build(framebuffer, params);

        m_ObjectIdResolvePSOCache.emplace(key, gp);
        return gp;
    }

    void SceneRenderer::ObjectIdResolvePass(nri::CommandBuffer *cmd, Ref<CameraRenderTarget> target)
    {
        IGN_PROFILE_FUNCTION();

        if (!cmd || !target || !target->sceneRT || target->msaaSampleCount <= 1 || target->sceneRT->GetColorAttachmentCount() < 2)
            return;

        Ref<Texture> msaaObjectId = target->sceneRT->GetColorAttachment(1);
        if (!msaaObjectId || !msaaObjectId->GetHandle() || !msaaObjectId->GetShaderResourceView())
            return;

        const uint32_t width = static_cast<uint32_t>(std::max(target->sceneRT->GetWidth(), 1u));
        const uint32_t height = static_cast<uint32_t>(std::max(target->sceneRT->GetHeight(), 1u));
        if (!target->objectIdResolveRT)
        {
            RenderTargetCreateInfo createInfo = {};
            createInfo.width = width;
            createInfo.height = height;
            createInfo.sampleCount = 1;
            FramebufferAttachments objIdResolveAtt{ "[Scene Object ID Resolve]", nri::Format::R32_UINT, nri::Layout::COLOR_ATTACHMENT };
            objIdResolveAtt.allowHostReadback = true;
            createInfo.attachments = { objIdResolveAtt };
            target->objectIdResolveRT = RenderTarget::Create(createInfo, "[Scene Renderer] Object ID Resolve RT");
        }
        else if (target->objectIdResolveRT->GetWidth() != width || target->objectIdResolveRT->GetHeight() != height)
        {
            target->objectIdResolveRT->Resize(width, height);
        }

        RenderTarget *framebuffer = target->objectIdResolveRT.get();
        if (!framebuffer)
            return;

        Ref<GraphicsPipeline> pso = GetObjectIdResolvePSO(framebuffer);
        if (!pso || !pso->GetHandle())
            return;

        const auto &nri = DeviceManager::GetInstance()->GetCoreInterface();

        nri::PipelineLayout *layout = pso->GetPipelineLayout();
        FXAABindingKey bindKey{ layout, msaaObjectId->GetShaderResourceView() };
        Ref<BindingSet> bindingSet;
        if (auto it = m_FXAABindingSetCache.find(bindKey); it != m_FXAABindingSetCache.end())
        {
            bindingSet = it->second;
        }
        else
        {
            BindingSetDesc desc = BindingSetDesc().AddItem(BindingSetItem::TextureSRV(0, msaaObjectId->GetShaderResourceView()));
            bindingSet = BindingSet::Create("ObjectIdResolve Binding Set", BindingSet::AllocateAndUpdate(layout, 0, desc));
            m_FXAABindingSetCache.emplace(bindKey, bindingSet);
        }
        if (!bindingSet || !bindingSet->GetHandle())
            return;

        framebuffer->BeginRendering(cmd, false, false, true);

        nri.CmdSetPipelineLayout(*cmd, nri::BindPoint::GRAPHICS, *layout);
        nri.CmdSetPipeline(*cmd, *pso->GetHandle());
        nri::SetDescriptorSetDesc setDesc = { 0, bindingSet->GetHandle(), nri::BindPoint::GRAPHICS };
        nri.CmdSetDescriptorSet(*cmd, setDesc);

        nri::VertexBufferDesc vbDesc = {};
        vbDesc.buffer = m_CompositeVertexBuffer->GetHandle();
        vbDesc.offset = 0;
        vbDesc.stride = sizeof(VertexScreen);
        nri.CmdSetVertexBuffers(*cmd, 0, &vbDesc, 1);

        nri::DrawDesc drawDesc = {};
        drawDesc.instanceNum = 1;
        drawDesc.vertexNum = 6;
        nri.CmdDraw(*cmd, drawDesc);

        framebuffer->EndRendering(cmd);
    }


}
