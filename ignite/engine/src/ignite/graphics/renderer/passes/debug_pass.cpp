// Copyright (c) 2026 Evangelion Manuhutu

#include "ignite_pch.hpp"
#include "scene_renderer_internal.hpp"

namespace ignite
{
    void SceneRenderer::DebugPass(nri::CommandBuffer *cmd, ICamera *camera, RenderTarget *framebuffer, FrameContext *frameContext)
    {
        if (m_FramePacket.drawDebug)
        {
            int gridPlaneMode = 0;
            if (camera && camera->projectionType == ProjectionType::Orthographic)
            {
                const glm::vec3 fwd = camera->GetForwardDirection();
                if (std::abs(fwd.z) > 0.995f)
                    gridPlaneMode = 1;
                else if (std::abs(fwd.x) > 0.995f)
                    gridPlaneMode = 2;
            }
            const bool use2DGridStyle = (gridPlaneMode == 1);
            DrawDebugGrid(cmd, framebuffer, frameContext, use2DGridStyle ? sceneRenderSettings.worldGrid2D : sceneRenderSettings.worldGrid3D, gridPlaneMode);
        }

        DrawDebug2D(cmd, framebuffer, frameContext);
        DrawDebug3D(cmd, camera, framebuffer, frameContext);
    }


    void SceneRenderer::DrawDebugGrid(nri::CommandBuffer *cmd, RenderTarget *framebuffer, FrameContext *frameContext, const DebugGridStyle &style, int planeMode)
    {
        IGN_PROFILE_FUNCTION();

        if (!framebuffer)
            return;

        if (!style.enabled)
            return;

        DebugGrid_GPUData gpuData;
        gpuData.thinColor = style.thinColor;
        gpuData.thickColor = style.thickColor;
        gpuData.xAxisColor = style.xAxisColor;
        gpuData.yAxisColor = style.yAxisColor;
        gpuData.zAxisColor = style.zAxisColor;
        gpuData.settings0 = glm::vec4(glm::max(style.cellSize, 0.0001f), glm::max(style.minPixelsBetweenCells, 0.1f), glm::max(style.gridSize, 1.0f), glm::max(style.majorLineScale, 1.0f));
        gpuData.settings1 = glm::vec4(static_cast<float>(planeMode), style.enableXAxis ? 1.0f : 0.0f, style.enableYAxis ? 1.0f : 0.0f, style.enableZAxis ? 1.0f : 0.0f);

        // Set buffer data before bind it
        m_DebugGridBuffer.SetData(&gpuData, sizeof(gpuData));

        // Bind buffer
        Ref<GraphicsPipeline> gridPipeline = GetDebugGridPSO(framebuffer);
        if (!gridPipeline || !gridPipeline->GetHandle())
            return;

        Ref<BindingSet> bindingSet = GetOrCreateDebugGridBindingSet(gridPipeline->GetPipelineLayout(),
            frameContext->cameraBuffer, m_DebugGridBuffer);
        if (!bindingSet || !bindingSet->GetHandle())
            return;

        const bool startedRendering = !framebuffer->IsRendering();
        if (startedRendering)
            framebuffer->BeginRendering(cmd, false, false);

        const auto &nri = DeviceManager::GetInstance()->GetCoreInterface();
        nri.CmdSetPipelineLayout(*cmd, nri::BindPoint::GRAPHICS, *gridPipeline->GetPipelineLayout());
        nri.CmdSetPipeline(*cmd, *gridPipeline->GetHandle());

        nri::SetDescriptorSetDesc setDesc = { 0, bindingSet->GetHandle(), nri::BindPoint::GRAPHICS };
        nri.CmdSetDescriptorSet(*cmd, setDesc);

        nri::DrawDesc drawDesc = {};
        drawDesc.instanceNum = 1;
        drawDesc.vertexNum = 6;
        nri.CmdDraw(*cmd, drawDesc);

        if (startedRendering)
            framebuffer->EndRendering(cmd);
    }

    void SceneRenderer::DrawDebug2D(nri::CommandBuffer *cmd, RenderTarget *framebuffer, FrameContext *frameContext)
    {
        IGN_PROFILE_FUNCTION();

        if (!framebuffer || !m_DebugRenderer2D)
            return;

        m_DebugRenderer2D->Begin(cmd);

        // 2D Physics debug draw
        const glm::vec4 kPhysicsDebugColor = glm::vec4(0.0f, 1.0f, 0.0f, 1.0f);
        constexpr int kCircleDebugSegments = 24;
        constexpr float kTwoPi = 6.28318530718f;

        if (m_FramePacket.drawDebug)
        {
            const glm::vec4 kEditBoundsColor(0.18f, 0.98f, 0.65f, 1.0f);
            auto boxCollider2DView = m_Scene->registry->view<TransformComponent, RenderingComponent, BoxCollider2DComponent>();
            for (entt::entity e : boxCollider2DView)
            {
                const auto &[tr, rc, box] = m_Scene->registry->get<TransformComponent, RenderingComponent, BoxCollider2DComponent>(e);
                if (!rc.visible || (!sceneRenderSettings.showPhysicsCollider && !box.editBounds))
                    continue;
                const glm::vec4 col = box.editBounds ? kEditBoundsColor : kPhysicsDebugColor;

                const glm::mat4 world = tr.world.GetMatrix();

                const glm::vec2 halfExtents = box.size;
                const glm::vec2 offset = box.offset;

                const glm::vec4 c0 = world * glm::vec4(offset.x - halfExtents.x, offset.y - halfExtents.y, 0.0f, 1.0f);
                const glm::vec4 c1 = world * glm::vec4(offset.x + halfExtents.x, offset.y - halfExtents.y, 0.0f, 1.0f);
                const glm::vec4 c2 = world * glm::vec4(offset.x + halfExtents.x, offset.y + halfExtents.y, 0.0f, 1.0f);
                const glm::vec4 c3 = world * glm::vec4(offset.x - halfExtents.x, offset.y + halfExtents.y, 0.0f, 1.0f);

                m_DebugRenderer2D->DrawLine(glm::vec3(c0), glm::vec3(c1), col);
                m_DebugRenderer2D->DrawLine(glm::vec3(c1), glm::vec3(c2), col);
                m_DebugRenderer2D->DrawLine(glm::vec3(c2), glm::vec3(c3), col);
                m_DebugRenderer2D->DrawLine(glm::vec3(c3), glm::vec3(c0), col);
            }

            auto circleCollider2DView = m_Scene->registry->view<TransformComponent, RenderingComponent, CircleCollider2DComponent>();
            for (entt::entity e : circleCollider2DView)
            {
                const auto &[tr, rc, circle] = m_Scene->registry->get<TransformComponent, RenderingComponent, CircleCollider2DComponent>(e);
                if (!rc.visible || (!sceneRenderSettings.showPhysicsCollider && !circle.editBounds))
                    continue;
                const glm::vec4 col = circle.editBounds ? kEditBoundsColor : kPhysicsDebugColor;

                const glm::mat4 world = tr.world.GetMatrix();
                const glm::vec3 centerWorld = glm::vec3(world * glm::vec4(circle.center, 0.0f, 1.0f));

                const float worldScaleX = glm::length(glm::vec2(world[0]));
                const float worldScaleY = glm::length(glm::vec2(world[1]));
                const float scaledRadius = circle.radius * glm::max(worldScaleX, worldScaleY);

                for (int i = 0; i < kCircleDebugSegments; ++i)
                {
                    const float t0 = (static_cast<float>(i) / static_cast<float>(kCircleDebugSegments)) * kTwoPi;
                    const float t1 = (static_cast<float>(i + 1) / static_cast<float>(kCircleDebugSegments)) * kTwoPi;

                    const glm::vec3 p0 = centerWorld + glm::vec3(std::cos(t0) * scaledRadius, std::sin(t0) * scaledRadius, 0.0f);
                    const glm::vec3 p1 = centerWorld + glm::vec3(std::cos(t1) * scaledRadius, std::sin(t1) * scaledRadius, 0.0f);

                    m_DebugRenderer2D->DrawLine(p0, p1, col);
                }
            }
        }
        m_DebugRenderer2D->Flush(framebuffer, frameContext->cameraBuffer);
        m_DebugRenderer2D->End();
    }

    void SceneRenderer::DrawDebug3D(nri::CommandBuffer *cmd, ICamera *camera, RenderTarget *framebuffer, FrameContext *frameContext)
    {
        IGN_PROFILE_FUNCTION();

        if (!framebuffer || !m_DebugRenderer2D || !m_Scene || !m_Scene->registry)
            return;

        const bool isPlaying = m_Scene->IsPlaying();
        const bool hasAIDebug = sceneRenderSettings.showNavMesh
            || sceneRenderSettings.showCrowdVelocities
            || sceneRenderSettings.showBTLabels
            || sceneRenderSettings.showPerceptionCones
            || sceneRenderSettings.showIKTargets
            || sceneRenderSettings.showRagdollColliders
            || sceneRenderSettings.showSkeletons;
        const bool hasPlayDebugOverlays = m_FramePacket.drawDebug && (
            sceneRenderSettings.showPhysicsCollider
            || sceneRenderSettings.showBoundingBox
            || sceneRenderSettings.showGIProbes);
        const bool hasCameraDebug = m_FramePacket.drawDebug
            && (!m_Scene->registry->view<VirtualCameraComponent>().empty()
                || !m_Scene->registry->view<SpringArmComponent>().empty());
        const bool hasPlayQueuedDebug = !m_Scene->GetDebugLines().empty() || !m_Scene->GetDebugWorldTexts().empty();

        if (!hasAIDebug && !hasPlayDebugOverlays && !hasPlayQueuedDebug && !hasCameraDebug && (!m_FramePacket.drawDebug || isPlaying))
            return;

        const bool allowEditorDebug = m_FramePacket.drawDebug && !isPlaying;

        const glm::vec4 kPhysicsDebugColor = glm::vec4(0.5f, 1.0f, 1.0f, 1.0f);
        constexpr int kCircleSegments = 24;
        constexpr float kTwoPi = 6.28318530718f;
        constexpr float kPi = 3.14159265359f;

        auto DrawCircleRing = [ this, kTwoPi ](const glm::vec3 &center, const glm::vec3 &axisA, const glm::vec3 &axisB, int segments, const glm::vec4 &color)
        {
            for (int i = 0; i < segments; ++i)
            {
                const float t0 = (static_cast<float>(i) / static_cast<float>(segments)) * kTwoPi;
                const float t1 = (static_cast<float>(i + 1) / static_cast<float>(segments)) * kTwoPi;

                const glm::vec3 p0 = center + axisA * std::cos(t0) + axisB * std::sin(t0);
                const glm::vec3 p1 = center + axisA * std::cos(t1) + axisB * std::sin(t1);
                m_DebugRenderer2D->DrawLine(p0, p1, color);
            }
        };

        auto DrawArc = [ this, kPi ](const glm::vec3 &center, const glm::vec3 &axisA, const glm::vec3 &axisB, int segments, const glm::vec4 &color)
        {
            for (int i = 0; i < segments; ++i)
            {
                const float t0 = (static_cast<float>(i) / static_cast<float>(segments)) * kPi;
                const float t1 = (static_cast<float>(i + 1) / static_cast<float>(segments)) * kPi;

                const glm::vec3 p0 = center + axisA * std::cos(t0) + axisB * std::sin(t0);
                const glm::vec3 p1 = center + axisA * std::cos(t1) + axisB * std::sin(t1);
                m_DebugRenderer2D->DrawLine(p0, p1, color);
            }
        };

        const glm::vec4 colliderColor(0.2f, 0.9f, 0.2f, 1.0f);
        const glm::vec4 editColliderColor(0.18f, 0.98f, 0.65f, 1.0f);
        const glm::vec4 boundsColor(0.7f, 0.2f, 0.8f, 1.0f);

        bool anyEditableCollider = false;
        if (allowEditorDebug)
        {
            for (entt::entity e : m_Scene->registry->view<BoxColliderComponent>())
                if (m_Scene->registry->get<BoxColliderComponent>(e).editBounds) { anyEditableCollider = true; break; }
            if (!anyEditableCollider)
                for (entt::entity e : m_Scene->registry->view<PlaneColliderComponent>())
                    if (m_Scene->registry->get<PlaneColliderComponent>(e).editBounds) { anyEditableCollider = true; break; }
            if (!anyEditableCollider)
                for (entt::entity e : m_Scene->registry->view<SphereColliderComponent>())
                    if (m_Scene->registry->get<SphereColliderComponent>(e).editBounds) { anyEditableCollider = true; break; }
            if (!anyEditableCollider)
                for (entt::entity e : m_Scene->registry->view<CapsuleColliderComponent>())
                    if (m_Scene->registry->get<CapsuleColliderComponent>(e).editBounds) { anyEditableCollider = true; break; }
            if (!anyEditableCollider)
                for (entt::entity e : m_Scene->registry->view<CharacterControllerComponent>())
                    if (m_Scene->registry->get<CharacterControllerComponent>(e).editBounds) { anyEditableCollider = true; break; }
        }

        const bool drawSelectedGI = allowEditorDebug && HasSelectedGIEntity();
        const bool drawWireDebug = m_FramePacket.drawDebug && (sceneRenderSettings.showBoundingBox || sceneRenderSettings.showPhysicsCollider || anyEditableCollider || sceneRenderSettings.showGIProbes || drawSelectedGI);
        const bool drawEntityNames = (m_FramePacket.drawDebug && sceneRenderSettings.showEntityNames) || m_Scene->showDebugEntityNames;
        const bool hasQueuedDebug = !m_Scene->GetDebugWorldTexts().empty() || !m_Scene->GetDebugLines().empty()
            || m_DebugRenderer.GetLineCount() > 0 || m_DebugRenderer.GetTextCount() > 0;

        const bool drawNavMesh = sceneRenderSettings.showNavMesh;
        const bool drawCrowdVelocities = sceneRenderSettings.showCrowdVelocities;

        const bool hasArrowsOrDecals = allowEditorDebug
            && (!m_Scene->registry->view<ArrowComponent>().empty()
                || !m_Scene->registry->view<DecalComponent>().empty()
                || !m_Scene->registry->view<AudioReverbZoneComponent>().empty()
                || !m_Scene->registry->view<StreamingVolumeComponent>().empty());

        if (drawWireDebug || drawEntityNames || hasQueuedDebug || drawNavMesh || drawCrowdVelocities || hasArrowsOrDecals || hasAIDebug || hasCameraDebug)
        {
            m_DebugRenderer2D->Begin(cmd);
        }

        if (m_FramePacket.drawDebug && (sceneRenderSettings.showGIProbes || drawSelectedGI))
        {
            const glm::vec4 giVolColor(0.2f, 0.85f, 1.0f, 1.0f);
            for (entt::entity e : m_Scene->registry->view<TransformComponent, IrradianceVolumeComponent>())
            {
                if (!sceneRenderSettings.showGIProbes && !IsEntitySelected(e))
                    continue;
                const auto &[tr, vc] = m_Scene->registry->get<TransformComponent, IrradianceVolumeComponent>(e);
                const glm::vec3 halfExt = glm::max(glm::abs(vc.extents * tr.world.scale), glm::vec3(0.5f));
                const AABB volAABB = AABB::FromMinMax(tr.world.translation - halfExt, tr.world.translation + halfExt);
                m_DebugRenderer2D->DrawAABB(volAABB, giVolColor);
            }

            auto drawOBB = [&](const glm::vec3 &center, const glm::quat &rot, const glm::vec3 &halfExt, const glm::vec4 &color)
            {
                const glm::mat3 r = glm::mat3_cast(rot);
                const glm::vec3 ax = r * glm::vec3(halfExt.x, 0.0f, 0.0f);
                const glm::vec3 ay = r * glm::vec3(0.0f, halfExt.y, 0.0f);
                const glm::vec3 az = r * glm::vec3(0.0f, 0.0f, halfExt.z);
                const glm::vec3 c[8] = {
                    center - ax - ay - az, center + ax - ay - az,
                    center + ax + ay - az, center - ax + ay - az,
                    center - ax - ay + az, center + ax - ay + az,
                    center + ax + ay + az, center - ax + ay + az
                };
                static constexpr int edges[12][2] = {
                    {0,1},{1,2},{2,3},{3,0},
                    {4,5},{5,6},{6,7},{7,4},
                    {0,4},{1,5},{2,6},{3,7}
                };
                for (const auto &edge : edges)
                {
                    m_DebugRenderer2D->DrawLine(c[edge[0]], c[edge[1]], color);
                }
            };

            const glm::vec4 rpInfColor(0.15f, 0.95f, 0.85f, 1.0f);
            const glm::vec4 rpProjColor(1.0f, 0.72f, 0.15f, 1.0f);
            for (entt::entity e : m_Scene->registry->view<TransformComponent, ReflectionProbeComponent>())
            {
                if (!sceneRenderSettings.showGIProbes && !IsEntitySelected(e))
                    continue;
                const auto &[tr, rp] = m_Scene->registry->get<TransformComponent, ReflectionProbeComponent>(e);
                const glm::vec3 worldScale = glm::abs(tr.world.scale);
                const glm::vec3 infExt = glm::max(glm::abs(rp.influenceExtents) * worldScale, glm::vec3(0.05f));
                const glm::vec3 projExt = glm::max(glm::abs(rp.projectionExtents) * worldScale, glm::vec3(0.05f));
                drawOBB(tr.world.translation, tr.world.rotation, infExt, rpInfColor);
                drawOBB(tr.world.translation, tr.world.rotation, projExt, rpProjColor);
            }
        }

        if (m_FramePacket.drawDebug && sceneRenderSettings.showBoundingBox)
        {
            // Draw bounding boxes
            for (entt::entity e : m_Scene->registry->view<TransformComponent, RenderingComponent, StaticMeshComponent>())
            {
                const auto &[tr, rc, smc] = m_Scene->registry->get<TransformComponent, RenderingComponent, StaticMeshComponent>(e);
                if (!rc.visible || smc.handle == AssetHandle(0))
                    continue;
                m_DebugRenderer2D->DrawAABB(smc.worldAABB, boundsColor);
            }

            for (entt::entity e : m_Scene->registry->view<TransformComponent, RenderingComponent, SkeletalMeshComponent>())
            {
                const auto &[tr, rc, smc] = m_Scene->registry->get<TransformComponent, RenderingComponent, SkeletalMeshComponent>(e);
                if (!rc.visible || smc.handle == AssetHandle(0))
                    continue;
                m_DebugRenderer2D->DrawAABB(smc.worldAABB, boundsColor);
            }

            for (entt::entity e : m_Scene->registry->view<TransformComponent, RenderingComponent, TerrainComponent>())
            {
                const auto &[tr, rc, tc] = m_Scene->registry->get<TransformComponent, RenderingComponent, TerrainComponent>(e);
                if (!rc.visible)
                    continue;

                glm::vec3 minPos = glm::vec3(std::numeric_limits<float>::max());
                glm::vec3 maxPos = glm::vec3(std::numeric_limits<float>::min());
                for (size_t idx = 0; idx < tc.chunks.size(); ++idx)
                {
                    auto &chunk = tc.chunks[idx];
                    if (!chunk.primitive || !chunk.primitive->vertexBuffer || !chunk.primitive->indexBuffer)
                        continue;

                    AABB worldBounds = chunk.bounds.Transform(tr.world.GetMatrix());
                    minPos = glm::min(minPos, worldBounds.min);
                    maxPos = glm::max(maxPos, worldBounds.max);
                    m_DebugRenderer2D->DrawAABB(worldBounds, { 0.9f, 0.9f, 0.9, 0.5f });
                }

                m_DebugRenderer2D->DrawAABB(AABB::FromMinMax(minPos, maxPos), boundsColor);
            }
        }

        if (m_FramePacket.drawDebug && (sceneRenderSettings.showPhysicsCollider || anyEditableCollider))
        {
            // Box Colliders
            for (entt::entity e : m_Scene->registry->view<TransformComponent, BoxColliderComponent>())
            {
                if (const auto *rc = m_Scene->registry->try_get<RenderingComponent>(e); rc && !rc->visible)
                    continue;

                const auto &[tr, box] = m_Scene->registry->get<TransformComponent, BoxColliderComponent>(e);
                if (!sceneRenderSettings.showPhysicsCollider && !box.editBounds)
                    continue;
                const glm::vec4 col = box.editBounds ? editColliderColor : colliderColor;
                const glm::vec3 centerWorld = tr.world.translation + tr.world.rotation * (box.center * tr.world.scale);
                const glm::vec3 sizeWorld = glm::abs(box.scale * tr.world.scale) * 2.0f;
                const glm::mat4 boxTransform = glm::translate(glm::mat4(1.0f), centerWorld)
                    * glm::toMat4(tr.world.rotation)
                    * glm::scale(glm::mat4(1.0f), sizeWorld);
                m_DebugRenderer2D->DrawBox(boxTransform, col);
            }

            // Sphere Colliders
            for (entt::entity e : m_Scene->registry->view<TransformComponent, SphereColliderComponent>())
            {
                if (const auto *rc = m_Scene->registry->try_get<RenderingComponent>(e); rc && !rc->visible)
                    continue;

                const auto &[tr, sphere] = m_Scene->registry->get<TransformComponent, SphereColliderComponent>(e);
                if (!sceneRenderSettings.showPhysicsCollider && !sphere.editBounds)
                    continue;
                const glm::vec4 col = sphere.editBounds ? editColliderColor : colliderColor;
                const glm::vec3 centerWorld = tr.world.translation + tr.world.rotation * (sphere.center * tr.world.scale);
                const float maxScale = glm::compMax(glm::abs(tr.world.scale));
                const float radiusWorld = sphere.radius * maxScale;

                const glm::vec3 axisX = (tr.world.rotation * glm::vec3(1.0f, 0.0f, 0.0f)) * radiusWorld;
                const glm::vec3 axisY = (tr.world.rotation * glm::vec3(0.0f, 1.0f, 0.0f)) * radiusWorld;
                const glm::vec3 axisZ = (tr.world.rotation * glm::vec3(0.0f, 0.0f, 1.0f)) * radiusWorld;

                DrawCircleRing(centerWorld, axisX, axisY, kCircleSegments, col);
                DrawCircleRing(centerWorld, axisX, axisZ, kCircleSegments, col);
                DrawCircleRing(centerWorld, axisY, axisZ, kCircleSegments, col);
            }

            // Capsule Colliders
            for (entt::entity e : m_Scene->registry->view<TransformComponent, CapsuleColliderComponent>())
            {
                if (const auto *rc = m_Scene->registry->try_get<RenderingComponent>(e); rc && !rc->visible)
                    continue;

                const auto &[tr, capsule] = m_Scene->registry->get<TransformComponent, CapsuleColliderComponent>(e);
                if (!sceneRenderSettings.showPhysicsCollider && !capsule.editBounds)
                    continue;
                const glm::vec4 col = capsule.editBounds ? editColliderColor : colliderColor;
                const float maxAxis = glm::compMax(glm::abs(tr.world.scale));
                const float scaledRadius = capsule.radius * maxAxis;
                const float scaledHalfHeight = glm::max(capsule.height * 0.5f - capsule.radius, 0.0f) * maxAxis;

                const glm::vec3 center = tr.world.translation + tr.world.rotation * (capsule.center * tr.world.scale);
                const glm::vec3 right = (tr.world.rotation * glm::vec3(1.0f, 0.0f, 0.0f)) * scaledRadius;
                const glm::vec3 forward = (tr.world.rotation * glm::vec3(0.0f, 0.0f, 1.0f)) * scaledRadius;
                const glm::vec3 upHeight = (tr.world.rotation * glm::vec3(0.0f, 1.0f, 0.0f)) * scaledHalfHeight;
                const glm::vec3 upRadius = (tr.world.rotation * glm::vec3(0.0f, 1.0f, 0.0f)) * scaledRadius;

                const glm::vec3 topCenter = center + upHeight;
                const glm::vec3 bottomCenter = center - upHeight;

                // Draw capsule as two circle rings and connecting lines
                DrawCircleRing(topCenter, right, forward, kCircleSegments, col);
                DrawCircleRing(bottomCenter, right, forward, kCircleSegments, col);

                // Draw connecting lines between the top and bottom circles
                m_DebugRenderer2D->DrawLine(topCenter + forward, bottomCenter + forward, col);
                m_DebugRenderer2D->DrawLine(topCenter - forward, bottomCenter - forward, col);
                m_DebugRenderer2D->DrawLine(topCenter + right, bottomCenter + right, col);
                m_DebugRenderer2D->DrawLine(topCenter - right, bottomCenter - right, col);

                // Draw arcs to represent the rounded ends of the capsule
                DrawArc(topCenter, forward, upRadius, kCircleSegments / 2, col);
                DrawArc(topCenter, right, upRadius, kCircleSegments / 2, col);
                DrawArc(bottomCenter, forward, -upRadius, kCircleSegments / 2, col);
                DrawArc(bottomCenter, right, -upRadius, kCircleSegments / 2, col);
            }

            // Character Controllers
            for (entt::entity e : m_Scene->registry->view<TransformComponent, CharacterControllerComponent>())
            {
                if (const auto *rc = m_Scene->registry->try_get<RenderingComponent>(e); rc && !rc->visible)
                    continue;

                const auto &[tr, cc] = m_Scene->registry->get<TransformComponent, CharacterControllerComponent>(e);
                if (!sceneRenderSettings.showPhysicsCollider && !cc.editBounds)
                    continue;
                const glm::vec4 col = cc.editBounds ? editColliderColor : colliderColor;
                const float maxAxis = glm::compMax(glm::abs(tr.world.scale));
                const float scaledRadius = cc.radius * maxAxis;
                const float scaledHalfHeight = glm::max(cc.height * 0.5f - cc.radius, 0.0f) * maxAxis;

                const glm::vec3 center = tr.world.translation + tr.world.rotation * (cc.center * tr.world.scale);
                const glm::vec3 right = (tr.world.rotation * glm::vec3(1.0f, 0.0f, 0.0f)) * scaledRadius;
                const glm::vec3 forward = (tr.world.rotation * glm::vec3(0.0f, 0.0f, 1.0f)) * scaledRadius;
                const glm::vec3 upHeight = (tr.world.rotation * glm::vec3(0.0f, 1.0f, 0.0f)) * scaledHalfHeight;
                const glm::vec3 upRadius = (tr.world.rotation * glm::vec3(0.0f, 1.0f, 0.0f)) * scaledRadius;

                const glm::vec3 topCenter = center + upHeight;
                const glm::vec3 bottomCenter = center - upHeight;

                // Draw capsule as two circle rings and connecting lines
                DrawCircleRing(topCenter, right, forward, kCircleSegments, col);
                DrawCircleRing(bottomCenter, right, forward, kCircleSegments, col);

                // Draw connecting lines between the top and bottom circles
                m_DebugRenderer2D->DrawLine(topCenter + forward, bottomCenter + forward, col);
                m_DebugRenderer2D->DrawLine(topCenter - forward, bottomCenter - forward, col);
                m_DebugRenderer2D->DrawLine(topCenter + right, bottomCenter + right, col);
                m_DebugRenderer2D->DrawLine(topCenter - right, bottomCenter - right, col);

                // Draw arcs to represent the rounded ends of the capsule
                DrawArc(topCenter, forward, upRadius, kCircleSegments / 2, col);
                DrawArc(topCenter, right, upRadius, kCircleSegments / 2, col);
                DrawArc(bottomCenter, forward, -upRadius, kCircleSegments / 2, col);
                DrawArc(bottomCenter, right, -upRadius, kCircleSegments / 2, col);
            }

            // Plane Colliders
            for (entt::entity e : m_Scene->registry->view<TransformComponent, PlaneColliderComponent>())
            {
                if (const auto *rc = m_Scene->registry->try_get<RenderingComponent>(e); rc && !rc->visible)
                    continue;

                const auto &[tr, plane] = m_Scene->registry->get<TransformComponent, PlaneColliderComponent>(e);
                if (!sceneRenderSettings.showPhysicsCollider && !plane.editBounds)
                    continue;
                const glm::vec4 col = plane.editBounds ? editColliderColor : colliderColor;
                const glm::vec3 centerWorld = tr.world.translation + tr.world.rotation * (plane.center * tr.world.scale);
                const glm::vec3 scaleWorld = glm::abs(plane.scale * tr.world.scale);
                const glm::mat4 planeMat = glm::translate(glm::mat4(1.0f), centerWorld) * glm::toMat4(tr.world.rotation);

                glm::vec3 p0 = glm::vec3(planeMat * glm::vec4(-0.5f * scaleWorld.x, 0.0f, -0.5f * scaleWorld.z, 1.0f));
                glm::vec3 p1 = glm::vec3(planeMat * glm::vec4(0.5f * scaleWorld.x, 0.0f, -0.5f * scaleWorld.z, 1.0f));
                glm::vec3 p2 = glm::vec3(planeMat * glm::vec4(0.5f * scaleWorld.x, 0.0f, 0.5f * scaleWorld.z, 1.0f));
                glm::vec3 p3 = glm::vec3(planeMat * glm::vec4(-0.5f * scaleWorld.x, 0.0f, 0.5f * scaleWorld.z, 1.0f));

                m_DebugRenderer2D->DrawLine(p0, p1, col);
                m_DebugRenderer2D->DrawLine(p1, p2, col);
                m_DebugRenderer2D->DrawLine(p2, p3, col);
                m_DebugRenderer2D->DrawLine(p3, p0, col);

                glm::vec3 normStart = centerWorld;
                glm::vec3 normEnd = centerWorld + (tr.world.rotation * glm::vec3(0.0f, 1.0f, 0.0f));
                m_DebugRenderer2D->DrawLine(normStart, normEnd, colliderColor);
            }

            // Mesh Colliders
            for (entt::entity e : m_Scene->registry->view<TransformComponent, MeshColliderComponent>())
            {
                if (const auto *rc = m_Scene->registry->try_get<RenderingComponent>(e); rc && !rc->visible)
                    continue;

                const auto &[tr, mc] = m_Scene->registry->get<TransformComponent, MeshColliderComponent>(e);
                const glm::vec3 centerWorld = tr.world.translation + tr.world.rotation * (mc.center * tr.world.scale);
                const glm::mat4 meshMat = glm::translate(glm::mat4(1.0f), centerWorld)
                    * glm::toMat4(tr.world.rotation)
                    * glm::scale(glm::mat4(1.0f), tr.world.scale);

                if (!mc.vertices.empty() && !mc.indices.empty())
                {
                    for (size_t i = 0; i + 2 < mc.indices.size(); i += 3)
                    {
                        glm::vec3 v0 = glm::vec3(meshMat * glm::vec4(mc.vertices[mc.indices[i]], 1.0f));
                        glm::vec3 v1 = glm::vec3(meshMat * glm::vec4(mc.vertices[mc.indices[i + 1]], 1.0f));
                        glm::vec3 v2 = glm::vec3(meshMat * glm::vec4(mc.vertices[mc.indices[i + 2]], 1.0f));

                        m_DebugRenderer2D->DrawLine(v0, v1, colliderColor);
                        m_DebugRenderer2D->DrawLine(v1, v2, colliderColor);
                        m_DebugRenderer2D->DrawLine(v2, v0, colliderColor);
                    }
                }
                else
                {
                    m_DebugRenderer2D->DrawBox(meshMat, colliderColor);
                }
            }

            // HeightField Colliders
            for (entt::entity e : m_Scene->registry->view<TransformComponent, RenderingComponent, HeightFieldColliderComponent>())
            {
                const auto &[tr, rc, hfc] = m_Scene->registry->get<TransformComponent, RenderingComponent, HeightFieldColliderComponent>(e);
                if (!rc.visible || hfc.sampleCount < 2 || hfc.heights.empty() || hfc.heights.size() != static_cast<size_t>(hfc.sampleCount) * static_cast<size_t>(hfc.sampleCount))
                    continue;

                const uint32_t sampleCount = hfc.sampleCount;
                const uint32_t stride = std::max(1u, sampleCount / 64u);
                const glm::mat4 worldMat = tr.world.GetMatrix();

                for (uint32_t z = 0; z < sampleCount - 1; z += stride)
                {
                    const uint32_t nextZ = std::min(z + stride, sampleCount - 1);
                    for (uint32_t x = 0; x < sampleCount - 1; x += stride)
                    {
                        const uint32_t nextX = std::min(x + stride, sampleCount - 1);

                        auto getPos = [&](uint32_t ix, uint32_t iz) -> glm::vec3
                        {
                            float h = hfc.heights[iz * sampleCount + ix];
                            glm::vec3 loc = hfc.center + glm::vec3(static_cast<float>(ix), h, static_cast<float>(iz)) * hfc.scale;
                            return glm::vec3(worldMat * glm::vec4(loc, 1.0f));
                        };

                        glm::vec3 v00 = getPos(x, z);
                        glm::vec3 v10 = getPos(nextX, z);
                        glm::vec3 v01 = getPos(x, nextZ);
                        glm::vec3 v11 = getPos(nextX, nextZ);

                        m_DebugRenderer2D->DrawLine(v00, v10, colliderColor);
                        m_DebugRenderer2D->DrawLine(v00, v01, colliderColor);
                        m_DebugRenderer2D->DrawLine(v10, v01, colliderColor);
                        m_DebugRenderer2D->DrawLine(v10, v11, colliderColor);
                        m_DebugRenderer2D->DrawLine(v01, v11, colliderColor);
                    }
                }
            }

            // Terrain HeightField Colliders Debug Draw
            for (entt::entity e : m_Scene->registry->view<TransformComponent, RenderingComponent, TerrainComponent>())
            {
                const auto &[tr, rc, tc] = m_Scene->registry->get<TransformComponent, RenderingComponent, TerrainComponent>(e);
                if (!rc.visible || !tc.data || tc.data->heightmap.empty() || tc.data->resolution < 2)
                    continue;

                const uint32_t res = tc.data->resolution;
                const uint32_t stride = std::max(1u, res / 64u);
                const float step = tc.worldSize / static_cast<float>(res - 1);
                const float halfSize = tc.worldSize * 0.5f;
                const glm::mat4 worldMat = tr.world.GetMatrix();

                for (uint32_t z = 0; z < res - 1; z += stride)
                {
                    const uint32_t nextZ = std::min(z + stride, res - 1);
                    for (uint32_t x = 0; x < res - 1; x += stride)
                    {
                        const uint32_t nextX = std::min(x + stride, res - 1);

                        auto getPos = [&](uint32_t ix, uint32_t iz) -> glm::vec3
                        {
                            float posX = static_cast<float>(ix) * step - halfSize;
                            float posZ = static_cast<float>(iz) * step - halfSize;
                            float posY = tc.data->GetHeight(ix, iz) * tc.maxHeight;
                            return glm::vec3(worldMat * glm::vec4(posX, posY, posZ, 1.0f));
                        };

                        glm::vec3 v00 = getPos(x, z);
                        glm::vec3 v10 = getPos(nextX, z);
                        glm::vec3 v01 = getPos(x, nextZ);
                        glm::vec3 v11 = getPos(nextX, nextZ);

                        m_DebugRenderer2D->DrawLine(v00, v10, colliderColor);
                        m_DebugRenderer2D->DrawLine(v00, v01, colliderColor);
                        m_DebugRenderer2D->DrawLine(v10, v01, colliderColor);
                        m_DebugRenderer2D->DrawLine(v10, v11, colliderColor);
                        m_DebugRenderer2D->DrawLine(v01, v11, colliderColor);
                    }
                }
            }

            // Physics Joint debug visualization
            for (const entt::entity e : m_Scene->registry->view<TransformComponent, PhysicsJointComponent>())
            {
                const auto &[trA, jointComp] = m_Scene->registry->get<TransformComponent, PhysicsJointComponent>(e);
                const auto &d = jointComp.desc;

                bool isBroken = false;
                if (auto rtJoint = jointComp.runtimeJoint.lock())
                {
                    isBroken = rtJoint->IsBroken();
                }

                const glm::vec4 jointColor = (!d.enabled || isBroken)
                    ? glm::vec4(0.95f, 0.25f, 0.25f, 1.0f)
                    : glm::vec4(1.0f, 0.65f, 0.1f, 1.0f);
                const glm::vec4 linkColor = glm::vec4(0.2f, 0.85f, 1.0f, 1.0f);
                const glm::vec4 axisColor = glm::vec4(0.95f, 0.2f, 0.85f, 1.0f);

                glm::vec3 anchorA = (d.space == physics::JointSpace::Local)
                    ? (trA.world.translation + trA.world.rotation * (trA.world.scale * d.localAnchorA))
                    : d.localAnchorA;

                glm::vec3 axisA = (d.space == physics::JointSpace::Local)
                    ? (trA.world.rotation * d.localAxisA)
                    : d.localAxisA;
                if (glm::length2(axisA) > 1e-6f)
                    axisA = glm::normalize(axisA);
                else
                    axisA = glm::vec3(1.0f, 0.0f, 0.0f);

                glm::vec3 normalA = (d.space == physics::JointSpace::Local)
                    ? (trA.world.rotation * d.localNormalA)
                    : d.localNormalA;
                normalA = normalA - glm::dot(normalA, axisA) * axisA;
                if (glm::length2(normalA) > 1e-6f)
                    normalA = glm::normalize(normalA);
                else
                    normalA = glm::abs(axisA.y) < 0.9f ? glm::normalize(glm::cross(axisA, glm::vec3(0.0f, 1.0f, 0.0f))) : glm::normalize(glm::cross(axisA, glm::vec3(1.0f, 0.0f, 0.0f)));

                // Draw marker at anchorA
                constexpr float markerSize = 0.12f;
                m_DebugRenderer2D->DrawLine(anchorA - glm::vec3(markerSize, 0.0f, 0.0f), anchorA + glm::vec3(markerSize, 0.0f, 0.0f), jointColor);
                m_DebugRenderer2D->DrawLine(anchorA - glm::vec3(0.0f, markerSize, 0.0f), anchorA + glm::vec3(0.0f, markerSize, 0.0f), jointColor);
                m_DebugRenderer2D->DrawLine(anchorA - glm::vec3(0.0f, 0.0f, markerSize), anchorA + glm::vec3(0.0f, 0.0f, markerSize), jointColor);

                // Line from entity A origin to anchor A
                m_DebugRenderer2D->DrawLine(trA.world.translation, anchorA, jointColor);

                // Connected entity visualization
                if (jointComp.connectedEntity != UUID(0))
                {
                    Entity connected = SceneManager::GetEntity(m_Scene.get(), jointComp.connectedEntity);
                    if (connected.IsValid())
                    {
                        const auto &trB = connected.GetTransform();
                        glm::vec3 anchorB = anchorA;
                        if (!d.autoConfigureConnected || d.type == physics::JointType::Distance)
                        {
                            anchorB = (d.space == physics::JointSpace::Local)
                                ? (trB.world.translation + trB.world.rotation * (trB.world.scale * d.localAnchorB))
                                : d.localAnchorB;
                        }

                        m_DebugRenderer2D->DrawLine(anchorA, anchorB, linkColor);
                        m_DebugRenderer2D->DrawLine(anchorB, trB.world.translation, linkColor);
                    }
                }

                // Joint-type specific gizmos
                if (d.type == physics::JointType::Hinge)
                {
                    m_DebugRenderer2D->DrawLine(anchorA - axisA * 0.35f, anchorA + axisA * 0.35f, axisColor);
                    m_DebugRenderer2D->DrawLine(anchorA, anchorA + normalA * 0.3f, jointColor);
                    if (d.enableLimits)
                    {
                        const glm::vec3 minDir = glm::angleAxis(glm::radians(d.limitsMin), axisA) * normalA;
                        const glm::vec3 maxDir = glm::angleAxis(glm::radians(d.limitsMax), axisA) * normalA;
                        m_DebugRenderer2D->DrawLine(anchorA, anchorA + minDir * 0.3f, linkColor);
                        m_DebugRenderer2D->DrawLine(anchorA, anchorA + maxDir * 0.3f, linkColor);
                    }
                }
                else if (d.type == physics::JointType::Slider)
                {
                    const float minLim = d.enableLimits ? d.limitsMin : -0.5f;
                    const float maxLim = d.enableLimits ? d.limitsMax : 0.5f;
                    const glm::vec3 pMin = anchorA + axisA * minLim;
                    const glm::vec3 pMax = anchorA + axisA * maxLim;
                    m_DebugRenderer2D->DrawLine(pMin, pMax, axisColor);
                    m_DebugRenderer2D->DrawLine(pMin - normalA * 0.1f, pMin + normalA * 0.1f, jointColor);
                    m_DebugRenderer2D->DrawLine(pMax - normalA * 0.1f, pMax + normalA * 0.1f, jointColor);
                }
                else if (d.type == physics::JointType::Cone)
                {
                    const float coneLen = 0.4f;
                    const float halfAngleRad = glm::radians(glm::clamp(d.halfConeAngle, 0.0f, 180.0f));
                    const glm::vec3 biNormalA = glm::normalize(glm::cross(axisA, normalA));
                    const glm::vec3 r0 = glm::angleAxis(halfAngleRad, normalA) * axisA;
                    const glm::vec3 r1 = glm::angleAxis(-halfAngleRad, normalA) * axisA;
                    const glm::vec3 r2 = glm::angleAxis(halfAngleRad, biNormalA) * axisA;
                    const glm::vec3 r3 = glm::angleAxis(-halfAngleRad, biNormalA) * axisA;
                    m_DebugRenderer2D->DrawLine(anchorA, anchorA + axisA * coneLen, axisColor);
                    m_DebugRenderer2D->DrawLine(anchorA, anchorA + r0 * coneLen, jointColor);
                    m_DebugRenderer2D->DrawLine(anchorA, anchorA + r1 * coneLen, jointColor);
                    m_DebugRenderer2D->DrawLine(anchorA, anchorA + r2 * coneLen, jointColor);
                    m_DebugRenderer2D->DrawLine(anchorA, anchorA + r3 * coneLen, jointColor);
                }
            }
        }

        DebugRenderer passDebug;
        if (m_FramePacket.drawDebug && sceneRenderSettings.showPhysicsCollider && m_Scene->IsRunning() && m_Scene->GetPhysics3D())
        {
            physics::PhysicsDebugDrawSettings physDbg;
            physDbg.drawShapes = true;
            physDbg.drawConstraints = true;
            physDbg.wireframe = true;
            m_Scene->GetPhysics3D()->DrawDebug([&](const glm::vec3 &a, const glm::vec3 &b, const glm::vec4 &c)
            {
                passDebug.DrawLine(a, b, c);
            }, physDbg);
        }

        for (const auto &line : m_Scene->GetDebugLines())
        {
            m_DebugRenderer2D->DrawLine(line.p0, line.p1, line.color);
        }

        if (sceneRenderSettings.showPerceptionCones)
        {
            for (entt::entity e : m_Scene->registry->view<TransformComponent, BehaviorTreeComponent>())
            {
                const auto &[tr, btc] = m_Scene->registry->get<TransformComponent, BehaviorTreeComponent>(e);
                const glm::vec3 fwd = tr.world.rotation * glm::vec3(0.0f, 0.0f, 1.0f);
                btc.perception.DrawDebug(passDebug, tr.world.translation, fwd);
            }
        }

        if (sceneRenderSettings.showIKTargets)
        {
            const glm::vec4 leftColor(0.25f, 0.95f, 1.0f, 1.0f);
            const glm::vec4 rightColor(0.35f, 1.0f, 0.35f, 1.0f);
            const glm::vec4 lookColor(1.0f, 0.25f, 0.95f, 1.0f);
            for (entt::entity e : m_Scene->registry->view<TransformComponent, SkeletalMeshComponent>())
            {
                const auto &smc = m_Scene->registry->get<SkeletalMeshComponent>(e);
                const auto &ik = smc.runtimeIKState;
                if (ik.leftFootHit)
                {
                    passDebug.DrawLine(ik.leftFootRayStartWorld, ik.leftFootTargetWorld, leftColor);
                    passDebug.DrawWireSphere(ik.leftFootTargetWorld, 0.08f, leftColor, 10);
                }
                if (ik.rightFootHit)
                {
                    passDebug.DrawLine(ik.rightFootRayStartWorld, ik.rightFootTargetWorld, rightColor);
                    passDebug.DrawWireSphere(ik.rightFootTargetWorld, 0.08f, rightColor, 10);
                }
                if (ik.lookAtActive)
                {
                    passDebug.DrawLine(ik.lookAtHeadWorld, ik.lookAtTargetWorld, lookColor);
                    passDebug.DrawWireSphere(ik.lookAtTargetWorld, 0.12f, lookColor, 12);
                }
            }
        }

        if (sceneRenderSettings.showRagdollColliders)
        {
            for (entt::entity e : m_Scene->registry->view<RagdollComponent>())
            {
                const auto &rc = m_Scene->registry->get<RagdollComponent>(e);
                if (rc.runtimeRagdoll && rc.runtimeRagdoll->IsActive())
                    rc.runtimeRagdoll->DrawDebug(passDebug);
            }
        }

        const glm::vec3 camPosForFlush = camera ? camera->position : glm::vec3(0.0f);
        passDebug.Flush(*m_DebugRenderer2D, Renderer::GetDefaultFont(), camPosForFlush);
        if (m_FramePacket.drawDebug)
        {
            m_DebugRenderer.Flush(*m_DebugRenderer2D, Renderer::GetDefaultFont(), camPosForFlush);
        }

        if (!m_Scene->GetDebugWorldTexts().empty())
        {
            Ref<Font> debugFont = Renderer::GetDefaultFont();
            if (debugFont && debugFont->IsReady() && debugFont->GetAtlasTexture() && debugFont->GetAtlasTexture()->IsReady())
            {
                const glm::mat4 camView = camera ? camera->GetView() : glm::mat4(1.0f);
                const glm::vec3 camRight(camView[0][0], camView[1][0], camView[2][0]);
                const glm::vec3 camUp(camView[0][1], camView[1][1], camView[2][1]);
                const glm::vec3 camFwd = glm::cross(camRight, camUp);
                glm::mat4 billboardRot(1.0f);
                billboardRot[0] = glm::vec4(camRight, 0.0f);
                billboardRot[1] = glm::vec4(camUp, 0.0f);
                billboardRot[2] = glm::vec4(camFwd, 0.0f);

                for (const auto &item : m_Scene->GetDebugWorldTexts())
                {
                    if (item.text.empty())
                        continue;

                    const glm::mat4 mat = item.billboard
                        ? (glm::translate(glm::mat4(1.0f), item.position) * billboardRot * glm::scale(glm::mat4(1.0f), glm::vec3(item.scale)))
                        : (glm::translate(glm::mat4(1.0f), item.position) * glm::scale(glm::mat4(1.0f), glm::vec3(item.scale)));

                    m_DebugRenderer2D->DrawString(item.text, debugFont, item.color, mat, 0.0f, 0.0f, 0xFFFFFFFFu, false, item.center);
                }
            }
        }

        if (drawNavMesh)
        {
            const glm::vec4 volumeBoundsColor(0.15f, 0.75f, 0.95f, 0.55f);
            const glm::vec4 navGridColor(0.12f, 0.85f, 0.95f, 0.45f);
            const glm::vec4 navBoundaryColor(1.0f, 0.55f, 0.12f, 0.95f);

            for (entt::entity e : m_Scene->registry->view<NavMeshComponent>())
            {
                const auto &nmc = m_Scene->registry->get<NavMeshComponent>(e);
                m_DebugRenderer2D->DrawAABB(AABB::FromMinMax(nmc.settings.boundsMin, nmc.settings.boundsMax), volumeBoundsColor);

                if (nmc.navMesh && nmc.navMesh->IsBuilt())
                {
                    const auto &nodes = nmc.navMesh->GetNodes();
                    const auto &cellToNode = nmc.navMesh->GetCellToNode();
                    const int32_t gw = nmc.navMesh->GetGridWidth();
                    const int32_t gh = nmc.navMesh->GetGridHeight();
                    const float cellSize = std::max(0.1f, nmc.settings.cellSize);
                    const float halfCell = cellSize * 0.48f;
                    const float maxTanSlope = std::tan(glm::radians(std::clamp(nmc.settings.maxSlopeDegrees, 0.0f, 89.0f)));
                    const float allowedCardinalDeltaY = std::max(nmc.settings.maxStepHeight, cellSize * maxTanSlope + 0.05f);
                    const glm::vec3 lift(0.0f, 0.04f, 0.0f);

                    for (size_t i = 0; i < nodes.size(); ++i)
                    {
                        const NavNode &n = nodes[i];
                        const glm::vec3 c = n.center + lift;
                        if (!n.walkable)
                        {
                            const glm::vec4 blockedColor(1.0f, 0.2f, 0.2f, 0.95f);
                            const float bx = halfCell * 0.85f;
                            m_DebugRenderer2D->DrawLine(c + glm::vec3(-bx, 0.02f, -bx), c + glm::vec3(bx, 0.02f, bx), blockedColor);
                            m_DebugRenderer2D->DrawLine(c + glm::vec3(bx, 0.02f, -bx), c + glm::vec3(-bx, 0.02f, bx), blockedColor);
                            continue;
                        }

                        // Draw walkable cell boundary edges against obstacles / unwalkable void in orange,
                        // and internal cardinal connections in translucent cyan.
                        const glm::vec3 c00 = c + glm::vec3(-halfCell, 0.0f, -halfCell);
                        const glm::vec3 c10 = c + glm::vec3( halfCell, 0.0f, -halfCell);
                        const glm::vec3 c11 = c + glm::vec3( halfCell, 0.0f,  halfCell);
                        const glm::vec3 c01 = c + glm::vec3(-halfCell, 0.0f,  halfCell);

                        auto isWalkableCell = [&](int32_t gx, int32_t gz) -> bool
                        {
                            if (gx < 0 || gx >= gw || gz < 0 || gz >= gh)
                                return false;
                            const int32_t nbIdx = cellToNode[static_cast<size_t>(gz) * static_cast<size_t>(gw) + static_cast<size_t>(gx)];
                            if (nbIdx < 0)
                                return false;
                            return std::abs(nodes[static_cast<size_t>(nbIdx)].center.y - n.center.y) <= allowedCardinalDeltaY;
                        };

                        if (!isWalkableCell(n.gx, n.gz - 1)) m_DebugRenderer2D->DrawLine(c00, c10, navBoundaryColor);
                        if (!isWalkableCell(n.gx + 1, n.gz)) m_DebugRenderer2D->DrawLine(c10, c11, navBoundaryColor);
                        if (!isWalkableCell(n.gx, n.gz + 1)) m_DebugRenderer2D->DrawLine(c11, c01, navBoundaryColor);
                        if (!isWalkableCell(n.gx - 1, n.gz)) m_DebugRenderer2D->DrawLine(c01, c00, navBoundaryColor);

                        // Cardinal links only (clean readable grid)
                        if (n.gx + 1 < gw)
                        {
                            const int32_t rightIdx = cellToNode[static_cast<size_t>(n.gz) * static_cast<size_t>(gw) + static_cast<size_t>(n.gx + 1)];
                            if (rightIdx >= 0 && std::abs(nodes[static_cast<size_t>(rightIdx)].center.y - n.center.y) <= allowedCardinalDeltaY)
                                m_DebugRenderer2D->DrawLine(c, nodes[static_cast<size_t>(rightIdx)].center + lift, navGridColor);
                        }
                        if (n.gz + 1 < gh)
                        {
                            const int32_t downIdx = cellToNode[static_cast<size_t>(n.gz + 1) * static_cast<size_t>(gw) + static_cast<size_t>(n.gx)];
                            if (downIdx >= 0 && std::abs(nodes[static_cast<size_t>(downIdx)].center.y - n.center.y) <= allowedCardinalDeltaY)
                                m_DebugRenderer2D->DrawLine(c, nodes[static_cast<size_t>(downIdx)].center + lift, navGridColor);
                        }
                    }
                }
            }
        }

        if (drawCrowdVelocities)
        {
            // NavAgent cylinders, A* paths, target beacons, and desired/actual velocity arrows
            const glm::vec4 pathColor(1.0f, 0.85f, 0.15f, 1.0f);
            const glm::vec4 targetColor(1.0f, 0.25f, 0.85f, 1.0f);
            const glm::vec4 desiredVelColor(0.2f, 0.95f, 1.0f, 1.0f);
            const glm::vec4 actualVelColor(0.25f, 1.0f, 0.35f, 1.0f);

            for (entt::entity e : m_Scene->registry->view<TransformComponent, NavAgentComponent>())
            {
                const auto &[tr, ag] = m_Scene->registry->get<TransformComponent, NavAgentComponent>(e);

                const glm::vec3 basePos = tr.world.translation;
                const glm::vec4 agentColor = ag.wasStuck ? glm::vec4(1.0f, 0.2f, 0.2f, 1.0f) : (ag.useRootMotion ? actualVelColor : desiredVelColor);
                DrawCircleRing(basePos + glm::vec3(0.0f, 0.05f, 0.0f), glm::vec3(ag.radius, 0.0f, 0.0f), glm::vec3(0.0f, 0.0f, ag.radius), 20, agentColor);
                DrawCircleRing(basePos + glm::vec3(0.0f, ag.height, 0.0f), glm::vec3(ag.radius, 0.0f, 0.0f), glm::vec3(0.0f, 0.0f, ag.radius), 20, agentColor);
                for (int k = 0; k < 4; ++k)
                {
                    const float ang = static_cast<float>(k) * (kPi * 0.5f);
                    const glm::vec3 off(std::cos(ang) * ag.radius, 0.0f, std::sin(ang) * ag.radius);
                    m_DebugRenderer2D->DrawLine(basePos + off + glm::vec3(0.0f, 0.05f, 0.0f), basePos + off + glm::vec3(0.0f, ag.height, 0.0f), agentColor);
                }

                if (ag.hasTarget)
                {
                    const glm::vec3 tgt = ag.targetPosition;
                    m_DebugRenderer2D->DrawLine(tgt, tgt + glm::vec3(0.0f, 1.2f, 0.0f), targetColor);
                    DrawCircleRing(tgt + glm::vec3(0.0f, 0.06f, 0.0f), glm::vec3(0.35f, 0.0f, 0.0f), glm::vec3(0.0f, 0.0f, 0.35f), 16, targetColor);
                }

                if (!ag.currentPath.empty())
                {
                    glm::vec3 prev = basePos + glm::vec3(0.0f, 0.12f, 0.0f);
                    for (size_t i = ag.pathCursor; i < ag.currentPath.size(); ++i)
                    {
                        const glm::vec3 wp = ag.currentPath[i] + glm::vec3(0.0f, 0.12f, 0.0f);
                        m_DebugRenderer2D->DrawLine(prev, wp, pathColor);
                        DrawCircleRing(wp, glm::vec3(0.14f, 0.0f, 0.0f), glm::vec3(0.0f, 0.0f, 0.14f), 8, pathColor);
                        prev = wp;
                    }
                }

                const glm::vec3 torso = basePos + glm::vec3(0.0f, ag.height * 0.55f, 0.0f);
                if (glm::length(ag.desiredVelocity) > 0.05f)
                    m_DebugRenderer2D->DrawLine(torso, torso + ag.desiredVelocity * 0.5f, desiredVelColor);
                if (glm::length(ag.runtimeVelocity) > 0.05f)
                    m_DebugRenderer2D->DrawLine(torso + glm::vec3(0.0f, 0.05f, 0.0f), torso + glm::vec3(0.0f, 0.05f, 0.0f) + ag.runtimeVelocity * 0.5f, actualVelColor);
            }
        }

        if (hasArrowsOrDecals)
        {
            const bool isPlaying = m_Scene->IsPlaying();
            for (entt::entity e : m_Scene->registry->view<TransformComponent, ArrowComponent>())
            {
                if (const auto *rc = m_Scene->registry->try_get<RenderingComponent>(e); rc && !rc->visible)
                    continue;
                const auto &[tr, arrow] = m_Scene->registry->get<TransformComponent, ArrowComponent>(e);
                if (arrow.editorOnly && isPlaying)
                    continue;

                const glm::vec3 start = tr.world.translation;
                const glm::vec3 forward = glm::normalize(tr.world.rotation * glm::vec3(0.0f, 0.0f, 1.0f));
                const float len = std::max(0.05f, arrow.length);
                const float head = std::clamp(arrow.headSize, 0.01f, len * 0.9f);
                const glm::vec3 end = start + forward * len;
                const glm::vec3 upRef = (std::abs(forward.y) > 0.95f) ? glm::vec3(1.0f, 0.0f, 0.0f) : glm::vec3(0.0f, 1.0f, 0.0f);
                const glm::vec3 right = glm::normalize(glm::cross(forward, upRef));
                const glm::vec3 up = glm::normalize(glm::cross(right, forward));
                const glm::vec3 base = end - forward * head;
                const float wing = head * 0.5f;

                m_DebugRenderer2D->DrawLine(start, end, arrow.color);
                m_DebugRenderer2D->DrawLine(end, base + right * wing, arrow.color);
                m_DebugRenderer2D->DrawLine(end, base - right * wing, arrow.color);
                m_DebugRenderer2D->DrawLine(end, base + up * wing, arrow.color);
                m_DebugRenderer2D->DrawLine(end, base - up * wing, arrow.color);
            }

            for (entt::entity e : m_Scene->registry->view<TransformComponent, DecalComponent>())
            {
                if (const auto *rc = m_Scene->registry->try_get<RenderingComponent>(e); rc && !rc->visible)
                    continue;
                const auto &[tr, decal] = m_Scene->registry->get<TransformComponent, DecalComponent>(e);
                if (!decal.visible)
                    continue;

                const glm::vec3 safeExtents = glm::max(glm::abs(decal.boxExtents), glm::vec3(0.01f));
                const glm::mat4 decalBox = tr.world.GetMatrix() * glm::scale(glm::mat4(1.0f), safeExtents);
                const glm::vec4 decalColor = glm::vec4(0.25f, 0.85f, 1.0f, 0.9f) * glm::vec4(glm::vec3(decal.tint), 1.0f);
                m_DebugRenderer2D->DrawBox(decalBox, decalColor);

                // Projection direction arrow along local -Y so artists can orient the decal box.
                const glm::vec3 center = tr.world.translation;
                const glm::vec3 projDir = glm::normalize(tr.world.rotation * glm::vec3(0.0f, -1.0f, 0.0f));
                const float projLen = std::max(0.25f, safeExtents.y * 0.5f);
                const glm::vec3 tip = center + projDir * projLen;
                const glm::vec3 side = glm::normalize(tr.world.rotation * glm::vec3(1.0f, 0.0f, 0.0f)) * (projLen * 0.2f);
                m_DebugRenderer2D->DrawLine(center, tip, decalColor);
                m_DebugRenderer2D->DrawLine(tip, tip - projDir * (projLen * 0.25f) + side, decalColor);
                m_DebugRenderer2D->DrawLine(tip, tip - projDir * (projLen * 0.25f) - side, decalColor);
            }
        }

        if (hasCameraDebug)
        {
            const glm::vec4 kCamArmColor(0.95f, 0.85f, 0.25f, 0.9f);
            const glm::vec4 kCamProbeColor(1.0f, 0.55f, 0.2f, 0.9f);
            const glm::vec4 kCamLockColor(0.35f, 0.95f, 0.85f, 0.9f);
            for (entt::entity e : m_Scene->registry->view<TransformComponent, VirtualCameraComponent>())
            {
                const auto &[tr, vc] = m_Scene->registry->get<TransformComponent, VirtualCameraComponent>(e);
                if (!vc.active)
                    continue;
                glm::vec3 pivot = tr.world.translation;
                if (vc.followTargetUUID != UUID(0))
                {
                    if (Entity follow = SceneManager::GetEntity(m_Scene.get(), vc.followTargetUUID); follow.IsValid() && follow.HasComponent<TransformComponent>())
                        pivot = follow.GetTransform().world.translation + vc.followOffset;
                }
                if (const auto *arm = m_Scene->registry->try_get<SpringArmComponent>(e))
                {
                    const glm::vec3 armPivot = pivot + tr.world.rotation * arm->socketOffset;
                    const glm::vec3 rayDir = tr.world.rotation * glm::vec3(0.0f, 0.0f, 1.0f);
                    const glm::vec3 endPt = armPivot + rayDir * arm->currentArmLength;
                    m_DebugRenderer2D->DrawLine(armPivot, endPt, kCamArmColor);
                    const float r = std::max(0.05f, arm->probeRadius);
                    m_DebugRenderer2D->DrawLine(endPt - glm::vec3(r, 0.0f, 0.0f), endPt + glm::vec3(r, 0.0f, 0.0f), kCamProbeColor);
                    m_DebugRenderer2D->DrawLine(endPt - glm::vec3(0.0f, r, 0.0f), endPt + glm::vec3(0.0f, r, 0.0f), kCamProbeColor);
                    m_DebugRenderer2D->DrawLine(endPt - glm::vec3(0.0f, 0.0f, r), endPt + glm::vec3(0.0f, 0.0f, r), kCamProbeColor);
                }
                if (vc.lookAtTargetUUID != UUID(0))
                {
                    if (Entity look = SceneManager::GetEntity(m_Scene.get(), vc.lookAtTargetUUID); look.IsValid() && look.HasComponent<TransformComponent>())
                        m_DebugRenderer2D->DrawLine(pivot, look.GetTransform().world.translation + glm::vec3(0.0f, 1.2f, 0.0f), kCamLockColor);
                }
            }
        }

        if (allowEditorDebug)
        {
            const glm::vec4 kReverbInnerColor(0.2f, 0.92f, 0.95f, 0.9f);
            const glm::vec4 kReverbOuterColor(0.18f, 0.52f, 0.85f, 0.65f);
            for (entt::entity e : m_Scene->registry->view<TransformComponent, AudioReverbZoneComponent>())
            {
                const auto &[tr, rz] = m_Scene->registry->get<TransformComponent, AudioReverbZoneComponent>(e);
                if (!rz.enabled)
                    continue;
                if (!IsEntitySelected(e) && !sceneRenderSettings.showBoundingBox)
                    continue;
                const glm::vec3 center = tr.world.translation;
                const glm::vec3 x(1.0f, 0.0f, 0.0f), y(0.0f, 1.0f, 0.0f), z(0.0f, 0.0f, 1.0f);
                const float rMin = std::max(0.05f, rz.minDistance);
                const float rMax = std::max(rMin, rz.maxDistance);
                DrawCircleRing(center, x * rMin, z * rMin, kCircleSegments, kReverbInnerColor);
                DrawCircleRing(center, x * rMin, y * rMin, kCircleSegments, kReverbInnerColor);
                DrawCircleRing(center, x * rMax, z * rMax, kCircleSegments, kReverbOuterColor);
                DrawCircleRing(center, y * rMax, z * rMax, kCircleSegments, kReverbOuterColor);
            }

            const glm::vec4 kStreamLoadedColor(0.95f, 0.72f, 0.15f, 0.95f);
            const glm::vec4 kStreamIdleColor(0.75f, 0.70f, 0.30f, 0.65f);
            for (entt::entity e : m_Scene->registry->view<TransformComponent, StreamingVolumeComponent>())
            {
                const auto &[tr, sv] = m_Scene->registry->get<TransformComponent, StreamingVolumeComponent>(e);
                if (!IsEntitySelected(e) && !sceneRenderSettings.showBoundingBox)
                    continue;
                const glm::vec4 col = sv.runtimeInside ? kStreamLoadedColor : kStreamIdleColor;
                const float r = std::max(0.1f, sv.triggerRadius);
                const glm::vec3 x(1.0f, 0.0f, 0.0f), y(0.0f, 1.0f, 0.0f), z(0.0f, 0.0f, 1.0f);
                DrawCircleRing(tr.world.translation, x * r, z * r, kCircleSegments, col);
                DrawCircleRing(tr.world.translation, x * r, y * r, kCircleSegments, col);
                DrawCircleRing(tr.world.translation, y * r, z * r, kCircleSegments, col);
            }
        }

        if (drawWireDebug || hasQueuedDebug || drawNavMesh || drawCrowdVelocities || hasArrowsOrDecals || hasAIDebug || hasCameraDebug)
        {
            m_DebugRenderer2D->Flush(framebuffer, frameContext->cameraBuffer, true);
            m_DebugRenderer2D->End();
        }

        // X-Ray Skeleton Debug Overlay (depth-disabled so bones are visible on top of Skeletal Mesh).
        if (sceneRenderSettings.showSkeletons)
        {
            DebugRenderer skelDebug;
            bool drewAnyBone = false;
            const glm::vec4 kBoneColor(0.22f, 0.90f, 1.0f, 0.95f);
            const glm::vec4 kJointColor(0.45f, 1.0f, 0.95f, 1.0f);
            const glm::vec4 kBoneColorSel(1.0f, 0.85f, 0.20f, 1.0f);
            const glm::vec4 kJointColorSel(0.55f, 1.0f, 0.35f, 1.0f);

            for (entt::entity e : m_Scene->registry->view<TransformComponent, SkeletalMeshComponent>())
            {
                if (const auto *rc = m_Scene->registry->try_get<RenderingComponent>(e); rc && !rc->visible)
                    continue;

                const auto &[tr, smc] = m_Scene->registry->get<TransformComponent, SkeletalMeshComponent>(e);
                if (smc.handle == AssetHandle(0))
                    continue;

                Ref<SkeletalMesh> skelMesh = ResolveAsset<SkeletalMesh>(smc.handle);
                if (!skelMesh || skelMesh->GetSkeletonHandle() == AssetHandle(0))
                    continue;

                Ref<Skeleton> skeleton = ResolveAsset<Skeleton>(skelMesh->GetSkeletonHandle());
                if (!skeleton || skeleton->joints.empty())
                    continue;

                const uint32_t entityId = static_cast<uint32_t>(e);
                const bool isSelected = std::find(m_SelectedEntities.begin(), m_SelectedEntities.end(), entityId) != m_SelectedEntities.end();
                const glm::vec4 boneCol = isSelected ? kBoneColorSel : kBoneColor;
                const glm::vec4 jointCol = isSelected ? kJointColorSel : kJointColor;

                const glm::mat4 entityWorld = tr.world.GetMatrix();
                const size_t jointCount = skeleton->joints.size();
                const bool useRuntimePose = (smc.globalJointTransforms.size() == jointCount);

                std::vector<glm::mat4> worldJoints(jointCount, glm::mat4(1.0f));
                for (size_t i = 0; i < jointCount; ++i)
                {
                    const glm::mat4 &modelJoint = useRuntimePose
                        ? smc.globalJointTransforms[i]
                        : skeleton->joints[i].globalTransform;
                    worldJoints[i] = entityWorld * modelJoint;
                }

                for (size_t i = 0; i < jointCount; ++i)
                {
                    const Joint &joint = skeleton->joints[i];
                    const glm::vec3 jPos(worldJoints[i][3]);
                    if (!std::isfinite(jPos.x) || !std::isfinite(jPos.y) || !std::isfinite(jPos.z))
                        continue;

                    skelDebug.DrawWireSphere(jPos, isSelected ? 0.024f : 0.018f, jointCol, 8);
                    drewAnyBone = true;

                    if (isSelected)
                    {
                        constexpr float kAxisLen = 0.06f;
                        const glm::vec3 axX = glm::normalize(glm::vec3(worldJoints[i][0]));
                        const glm::vec3 axY = glm::normalize(glm::vec3(worldJoints[i][1]));
                        const glm::vec3 axZ = glm::normalize(glm::vec3(worldJoints[i][2]));
                        if (std::isfinite(axX.x)) skelDebug.DrawLine(jPos, jPos + axX * kAxisLen, glm::vec4(1.0f, 0.25f, 0.25f, 0.9f));
                        if (std::isfinite(axY.x)) skelDebug.DrawLine(jPos, jPos + axY * kAxisLen, glm::vec4(0.25f, 1.0f, 0.35f, 0.9f));
                        if (std::isfinite(axZ.x)) skelDebug.DrawLine(jPos, jPos + axZ * kAxisLen, glm::vec4(0.30f, 0.60f, 1.0f, 0.9f));
                    }

                    const int32_t parentId = joint.parentJointId;
                    if (parentId >= 0 && static_cast<size_t>(parentId) < jointCount && parentId != static_cast<int32_t>(i))
                    {
                        const glm::vec3 pPos(worldJoints[static_cast<size_t>(parentId)][3]);
                        if (!std::isfinite(pPos.x) || !std::isfinite(pPos.y) || !std::isfinite(pPos.z))
                            continue;

                        const glm::vec3 dir = jPos - pPos;
                        const float len = glm::length(dir);
                        if (len > 1e-4f)
                        {
                            const glm::vec3 fwd = dir / len;
                            const glm::vec3 ref = std::abs(fwd.y) < 0.92f ? glm::vec3(0.0f, 1.0f, 0.0f) : glm::vec3(1.0f, 0.0f, 0.0f);
                            const glm::vec3 side = glm::normalize(glm::cross(fwd, ref));
                            const glm::vec3 up = glm::normalize(glm::cross(side, fwd));
                            const float bulge = std::clamp(len * 0.11f, 0.01f, 0.055f);
                            const glm::vec3 mid = pPos + fwd * (len * 0.18f);

                            const glm::vec3 r0 = mid + side * bulge;
                            const glm::vec3 r1 = mid + up * bulge;
                            const glm::vec3 r2 = mid - side * bulge;
                            const glm::vec3 r3 = mid - up * bulge;

                            // Tapered octahedral bone prism
                            skelDebug.DrawLine(pPos, r0, boneCol);
                            skelDebug.DrawLine(pPos, r1, boneCol);
                            skelDebug.DrawLine(pPos, r2, boneCol);
                            skelDebug.DrawLine(pPos, r3, boneCol);

                            skelDebug.DrawLine(r0, jPos, boneCol);
                            skelDebug.DrawLine(r1, jPos, boneCol);
                            skelDebug.DrawLine(r2, jPos, boneCol);
                            skelDebug.DrawLine(r3, jPos, boneCol);

                            skelDebug.DrawLine(r0, r1, boneCol);
                            skelDebug.DrawLine(r1, r2, boneCol);
                            skelDebug.DrawLine(r2, r3, boneCol);
                            skelDebug.DrawLine(r3, r0, boneCol);
                        }
                    }
                }
            }

            if (drewAnyBone)
            {
                m_DebugRenderer2D->Begin(cmd);
                skelDebug.Flush(*m_DebugRenderer2D, Renderer::GetDefaultFont(), camPosForFlush);
                m_DebugRenderer2D->Flush(framebuffer, frameContext->cameraBuffer, false);
                m_DebugRenderer2D->End();
            }
        }
    }

    void SceneRenderer::RenderGizmoOverlayText(nri::CommandBuffer *cmd, ICamera *camera, Ref<CameraRenderTarget> target, RenderTarget *nativeFramebuffer, FrameContext *frameContext)
    {
        IGN_PROFILE_FUNCTION();
        (void)frameContext;

        if (!cmd || !camera || !target || !nativeFramebuffer || !m_ScreenTextRenderer2D || !m_Scene || !m_Scene->registry)
            return;

        const bool isPlayMode = m_FramePacket.isGameCamera || m_Scene->IsPlaying();
        const bool allowEditorDebug = m_FramePacket.drawDebug && !isPlayMode;
        const bool drawEntityNames = !m_FramePacket.isGameCamera && ((m_FramePacket.drawDebug && sceneRenderSettings.showEntityNames) || m_Scene->showDebugEntityNames);
        const bool drawBTLabels = !m_FramePacket.isGameCamera && sceneRenderSettings.showBTLabels;
        const bool drawGizmoOverlay = allowEditorDebug && m_GizmoOverlayInfo.active;

        if (!drawGizmoOverlay && !drawEntityNames && !drawBTLabels)
            return;

        Ref<Font> overlayFont = Renderer::GetDefaultFont();
        if (!overlayFont || (!overlayFont->HasFontData() && !overlayFont->IsReady()))
            return;

        const uint32_t vpW = std::max(1u, nativeFramebuffer->GetWidth());
        const uint32_t vpH = std::max(1u, nativeFramebuffer->GetHeight());
        const float dpiScale = GetCameraDpiScale(camera);

        if (!target->screenCameraBuffer)
            target->screenCameraBuffer = ConstantBuffer::Create(sizeof(CameraBufferData), false, 1, "[SceneRenderer] Per-Viewport Screen Text Camera");

        CameraBufferData screenCamData;
        screenCamData.viewProjection = glm::ortho(0.0f, static_cast<float>(vpW), static_cast<float>(vpH), 0.0f, -1.0f, 1.0f);
        screenCamData.view = glm::mat4(1.0f);
        screenCamData.position = glm::vec4(0.0f, 0.0f, 0.0f, 1.0f);
        target->screenCameraBuffer->SetData(&screenCamData, sizeof(screenCamData));

        const glm::mat4 viewProj = camera->GetProjection() * camera->GetView();
        const glm::vec3 camPos = camera->position;
        auto projectToNative = [&](const glm::vec3 &worldPos, glm::vec2 &outScreen) -> bool
        {
            const glm::vec4 clip = viewProj * glm::vec4(worldPos, 1.0f);
            if (clip.w <= 1e-4f)
                return false;
            const glm::vec3 ndc = glm::vec3(clip) / clip.w;
            if (ndc.z < 0.0f || ndc.z > 1.0f)
                return false;
            outScreen.x = (ndc.x * 0.5f + 0.5f) * static_cast<float>(vpW);
            outScreen.y = (0.5f - ndc.y * 0.5f) * static_cast<float>(vpH);
            return outScreen.x >= -200.0f && outScreen.x <= static_cast<float>(vpW) + 200.0f
                && outScreen.y >= -100.0f && outScreen.y <= static_cast<float>(vpH) + 100.0f;
        };

        auto drawShadowed2D = [&](const std::string &str, float pxSize, const glm::vec4 &col, const glm::vec2 &pos, bool centerAlign)
        {
            if (str.empty())
                return;
            const glm::vec4 shadowCol(0.0f, 0.0f, 0.0f, col.a * 0.78f);
            m_ScreenTextRenderer2D->DrawString2D(str, overlayFont, pxSize, shadowCol, pos + glm::vec2(1.0f, 1.0f), 0.0f, 0.0f, 0xFFFFFFFFu, centerAlign, 0.0f, m_TAAFrameIndex);
            m_ScreenTextRenderer2D->DrawString2D(str, overlayFont, pxSize, col, pos, 0.0f, 0.0f, 0xFFFFFFFFu, centerAlign, 0.0f, m_TAAFrameIndex);
        };

        m_ScreenTextRenderer2D->Begin(cmd);

        if (drawEntityNames)
        {
            const float labelPx = std::max(13.0f * dpiScale, 8.0f);
            for (entt::entity e : m_Scene->registry->view<IDComponent, TransformComponent>())
            {
                if (const auto *rc = m_Scene->registry->try_get<RenderingComponent>(e); rc && !rc->visible)
                    continue;
                if (const auto *cam = m_Scene->registry->try_get<CameraComponent>(e); cam && cam->primary)
                    continue;
                if (m_Scene->registry->any_of<TextComponent>(e))
                    continue;

                const auto &[id, tr] = m_Scene->registry->get<IDComponent, TransformComponent>(e);
                if (id.name.empty())
                    continue;

                glm::vec3 labelPos = tr.world.translation + glm::vec3(0.0f, 0.5f, 0.0f);
                glm::vec4 labelColor(0.92f, 0.94f, 0.98f, 0.95f);

                if (const auto *smc = m_Scene->registry->try_get<StaticMeshComponent>(e); smc && smc->handle != AssetHandle(0))
                {
                    labelPos = glm::vec3((smc->worldAABB.min.x + smc->worldAABB.max.x) * 0.5f, smc->worldAABB.max.y + 0.3f, (smc->worldAABB.min.z + smc->worldAABB.max.z) * 0.5f);
                }
                if (const auto *skc = m_Scene->registry->try_get<SkeletalMeshComponent>(e); skc && skc->handle != AssetHandle(0))
                {
                    labelPos = glm::vec3((skc->worldAABB.min.x + skc->worldAABB.max.x) * 0.5f, skc->worldAABB.max.y + 0.35f, (skc->worldAABB.min.z + skc->worldAABB.max.z) * 0.5f);
                    labelColor = glm::vec4(1.0f, 0.86f, 0.35f, 1.0f);
                }
                if (const auto *cc = m_Scene->registry->try_get<CharacterControllerComponent>(e))
                {
                    labelPos = tr.world.translation + glm::vec3(0.0f, cc->height * 0.5f + 0.55f, 0.0f);
                    labelColor = glm::vec4(0.35f, 0.95f, 1.0f, 1.0f);
                }
                else if (const auto *rb = m_Scene->registry->try_get<RigidbodyComponent>(e); rb && rb->bodyType == physics::BodyType::Dynamic)
                {
                    labelColor = glm::vec4(0.45f, 1.0f, 0.55f, 1.0f);
                }

                if (glm::distance(camPos, labelPos) > 60.0f)
                    continue;

                glm::vec2 screenPos(0.0f);
                if (projectToNative(labelPos, screenPos))
                    drawShadowed2D(id.name, labelPx, labelColor, screenPos, true);
            }
        }

        if (drawBTLabels)
        {
            const float btPx = std::max(12.5f * dpiScale, 8.0f);
            for (entt::entity e : m_Scene->registry->view<TransformComponent, BehaviorTreeComponent>())
            {
                const auto &[tr, btc] = m_Scene->registry->get<TransformComponent, BehaviorTreeComponent>(e);
                std::string nodeLabel = (btc.runner && !btc.runner->GetActiveNodeName().empty())
                    ? btc.runner->GetActiveNodeName()
                    : btc.treeName;
                if (nodeLabel.empty())
                    continue;

                const glm::vec3 labelPos = tr.world.translation + glm::vec3(0.0f, 2.25f, 0.0f);
                if (glm::distance(camPos, labelPos) > 65.0f)
                    continue;

                glm::vec4 btCol(0.35f, 1.0f, 0.45f, 1.0f);
                if (nodeLabel.find("Combat") != std::string::npos || nodeLabel.find("Shoot") != std::string::npos || nodeLabel.find("Cover") != std::string::npos)
                    btCol = glm::vec4(1.0f, 0.32f, 0.25f, 1.0f);
                else if (nodeLabel.find("Investigate") != std::string::npos || nodeLabel.find("Search") != std::string::npos)
                    btCol = glm::vec4(1.0f, 0.85f, 0.2f, 1.0f);
                else if (nodeLabel.find("Ragdoll") != std::string::npos || nodeLabel.find("Recover") != std::string::npos)
                    btCol = glm::vec4(1.0f, 0.55f, 0.15f, 1.0f);

                glm::vec2 screenPos(0.0f);
                if (projectToNative(labelPos, screenPos))
                    drawShadowed2D("[" + nodeLabel + "]", btPx, btCol, screenPos, true);
            }
        }

        if (drawGizmoOverlay)
        {
            const float worldLblPx = std::max(13.0f * dpiScale, 8.0f);
            for (const auto &lbl : m_GizmoOverlayInfo.labels)
            {
                if (lbl.text.empty())
                    continue;
                glm::vec2 screenPos(0.0f);
                if (!projectToNative(lbl.worldPos, screenPos))
                    continue;
                const glm::vec4 col = lbl.emphasized
                    ? glm::mix(lbl.accentColor, glm::vec4(1.0f), 0.35f)
                    : glm::vec4(0.88f, 0.90f, 0.94f, 0.92f);
                drawShadowed2D(lbl.text, worldLblPx, col, screenPos, true);
            }

            if (!m_GizmoOverlayInfo.primaryText.empty())
            {
                const std::string line1 = m_GizmoOverlayInfo.titleText.empty()
                    ? m_GizmoOverlayInfo.primaryText
                    : (m_GizmoOverlayInfo.titleText + "  " + m_GizmoOverlayInfo.primaryText);
                const std::string &line2 = m_GizmoOverlayInfo.secondaryText;
                const float line1Px = std::max(14.0f * dpiScale, 8.0f);
                const float line2Px = std::max(12.5f * dpiScale, 8.0f);
                const glm::vec2 m1 = overlayFont->MeasureString2D(line1, line1Px, 0.0f, 0.0f, cmd);
                const glm::vec2 m2 = line2.empty() ? glm::vec2(0.0f) : overlayFont->MeasureString2D(line2, line2Px, 0.0f, 0.0f, cmd);
                const float estW = std::max(m1.x, m2.x) + 20.0f * dpiScale;
                const float cardH = (line2.empty() ? (m1.y + 12.0f * dpiScale) : (m1.y + m2.y + 16.0f * dpiScale));
                const float margin = 12.0f * dpiScale;
                const float cx = glm::clamp(m_GizmoOverlayInfo.primaryAnchorScreen.x + 20.0f * dpiScale, margin, std::max(margin, static_cast<float>(vpW) - estW - margin));
                const float cy = glm::clamp(m_GizmoOverlayInfo.primaryAnchorScreen.y - cardH - 16.0f * dpiScale, margin, std::max(margin, static_cast<float>(vpH) - cardH - margin));

                drawShadowed2D(line1, line1Px, glm::vec4(0.97f, 0.98f, 1.0f, 1.0f), glm::vec2(cx + 8.0f * dpiScale, cy + 4.0f * dpiScale), false);
                if (!line2.empty())
                {
                    drawShadowed2D(line2, line2Px, glm::mix(m_GizmoOverlayInfo.accentColor, glm::vec4(1.0f), 0.3f), glm::vec2(cx + 8.0f * dpiScale, cy + m1.y + 8.0f * dpiScale), false);
                }
            }
        }

        m_ScreenTextRenderer2D->Flush(nativeFramebuffer, target->screenCameraBuffer->GetDescriptor(), false);
        m_ScreenTextRenderer2D->End();
    }


    Ref<GraphicsPipeline> SceneRenderer::GetDebugGridPSO(RenderTarget *framebuffer)
    {
        if (!framebuffer)
            return nullptr;

        auto key = MakeFramebufferKey(framebuffer, nri::FillMode::SOLID);
        auto it = m_DebugGridPSOCache.find(key);
        if (it != m_DebugGridPSOCache.end())
        {
            return it->second;
        }

        const bool hasDepthAttachment = framebuffer->HasDepthAttachment();
        const bool isDebugMRT = framebuffer->GetColorAttachmentCount() > 1;

        GraphicsPipelineParams params;
        if (isDebugMRT)
        {
            // debugRT starts cleared to (0,0,0,0) and is composited with straight alpha lerp;
            // write straight RGBA directly so grid lines don't double-premultiply against compositeRT.
            params.enableBlend = false;
            params.colorWriteMask[0] = nri::ColorWriteBits::RGBA;
            for (size_t i = 1; i < std::size(params.colorWriteMask); ++i)
                params.colorWriteMask[i] = nri::ColorWriteBits::NONE;
        }
        else
        {
            params.enableBlend = true;
            params.srcBlend = nri::BlendFactor::SRC_ALPHA;
            params.destBlend = nri::BlendFactor::ONE_MINUS_SRC_ALPHA;
            params.srcBlendAlpha = nri::BlendFactor::ONE;
            params.destBlendAlpha = nri::BlendFactor::ONE_MINUS_SRC_ALPHA;
        }
        params.enableDepthWrite = false;
        params.enableDepthTest = hasDepthAttachment;
        params.enableDepthStencil = false;
        params.fillMode = nri::FillMode::SOLID;
        params.cullMode = nri::CullMode::NONE;
        params.depthFunc = nri::CompareOp::LESS_EQUAL;

        BindingLayoutDesc bindingLayoutDesc;
        bindingLayoutDesc.SetRegisterSpace(0);
        bindingLayoutDesc.SetVisibility(nri::StageBits::ALL);
        bindingLayoutDesc.AddItem(BindingLayoutItem::VolatileConstantBuffer(0));
        bindingLayoutDesc.AddItem(BindingLayoutItem::VolatileConstantBuffer(1));

        Ref<Shader> vertexShader = Shader::Create("resources/shaders/infinite_grid.vertex.hlsl", UMBRA_SHADER_TYPE_VERTEX, false);
        Ref<Shader> pixelShader = Shader::Create("resources/shaders/infinite_grid.pixel.hlsl", UMBRA_SHADER_TYPE_PIXEL, false);

        auto gp = GraphicsPipeline::Create("Infinite Grid Pipeline");
        gp->SetShaders({ vertexShader, pixelShader })
            .AddBindingLayout(bindingLayoutDesc)
            .Build(framebuffer, params);

        m_DebugGridPSOCache.emplace(key, gp);
        return gp;
    }

    Ref<BindingSet> SceneRenderer::GetOrCreateDebugGridBindingSet(nri::PipelineLayout *pipelineLayout, const ConstantBuffer &cameraBuffer, const ConstantBuffer &gridBuffer)
    {
        DebugGridBindingKey key{ pipelineLayout, cameraBuffer.GetDescriptor(), gridBuffer.GetDescriptor() };
        auto it = m_DebugGridBindingSetCache.find(key);
        if (it != m_DebugGridBindingSetCache.end())
        {
            return it->second;
        }

        auto bindingSetDesc = BindingSetDesc();
        bindingSetDesc.AddItem(BindingSetItem::ConstantBuffer(0, cameraBuffer.GetDescriptor())); // volatile
        bindingSetDesc.AddItem(BindingSetItem::ConstantBuffer(1, gridBuffer.GetDescriptor())); // volatile

        Ref<BindingSet> bindingSet = BindingSet::Create("Debug Grid Binding Set", BindingSet::AllocateAndUpdate(pipelineLayout, 0, bindingSetDesc));
        LOG_ASSERT(bindingSet && bindingSet->GetHandle(), "[Debug Grid] Failed to create binding set");
        if (bindingSet && bindingSet->GetHandle())
        {
            m_DebugGridBindingSetCache.emplace(key, bindingSet);
        }

        return bindingSet;
    }


}
