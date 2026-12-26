// Copyright (c) 2026 Evangelion Manuhutu

#include "ignite_pch.hpp"

#include "surface_cache_atlas.hpp"
#include "gpu_scene_buffer.hpp"
#include "ignite/asset/asset_manager.hpp"
#include "ignite/core/device/device_manager.hpp"
#include "ignite/core/logger.hpp"
#include "ignite/core/profiler/profiler.hpp"
#include "ignite/graphics/bindless_system.hpp"
#include "ignite/graphics/gpu_upload_sync.hpp"
#include "ignite/graphics/graphics_pipeline.hpp"
#include "ignite/graphics/objects/material.hpp"
#include "ignite/graphics/objects/mesh.hpp"
#include "ignite/graphics/render_target.hpp"
#include "ignite/graphics/renderer.hpp"
#include "ignite/graphics/shader.hpp"
#include "ignite/graphics/texture.hpp"
#include "ignite/scene/component.hpp"
#include "ignite/scene/scene.hpp"

#include <glm/gtc/matrix_transform.hpp>
#include <algorithm>
#include <cmath>
#include <cstring>

namespace ignite
{
    namespace
    {
        uint64_t MakeCardKey(uint64_t entityUUID, uint32_t localCardIdx)
        {
            return (entityUUID << 8) ^ static_cast<uint64_t>(localCardIdx + 1u);
        }

        uint32_t ChooseCardTileSize(const GPUCardDesc &card, float distToCam)
        {
            const float worldArea = (2.0f * card.extentX) * (2.0f * card.extentY);
            const float score = std::sqrt(std::max(worldArea, 0.01f)) / std::max(distToCam, 1.0f);
            if (score >= 0.40f) return 128u;
            if (score >= 0.14f) return 64u;
            return 32u;
        }
    }

    SurfaceCacheAtlas::SurfaceCacheAtlas(uint32_t atlasSize)
        : m_AtlasSize(std::max(atlasSize, 512u))
        , m_Allocator(std::max(atlasSize, 512u), 32u, 128u)
    {
        CreateAtlasTextures();
    }

    SurfaceCacheAtlas::~SurfaceCacheAtlas()
    {
        Shutdown();
    }

    nri::CullMode SurfaceCacheAtlas::InvertCullModeForYFlip(nri::CullMode cullMode)
    {
        if (cullMode == nri::CullMode::FRONT)
            return nri::CullMode::BACK;
        if (cullMode == nri::CullMode::BACK)
            return nri::CullMode::FRONT;
        return cullMode;
    }

    void SurfaceCacheAtlas::CreateAtlasTextures()
    {
        auto *dm = DeviceManager::GetInstance();
        if (!dm || !dm->GetDevice())
            return;

        const bool hasExtStorage = dm->IsStorageImageExtendedFormatsSupported();
        const nri::Format hdrRTFormat = nri::Format::R11_G11_B10_UFLOAT;
        const nri::Format hdrUAVFormat = hasExtStorage ? nri::Format::R11_G11_B10_UFLOAT : nri::Format::RGBA16_SFLOAT;

        auto makeRT = [&](nri::Format fmt, const char *name) -> Ref<Texture>
        {
            TextureCreateInfo info{};
            info.width = m_AtlasSize;
            info.height = m_AtlasSize;
            info.depth = 1;
            info.mipLevels = 1;
            info.arraySize = 1;
            info.sampleCount = 1;
            info.dimension = nri::TextureType::TEXTURE_2D;
            info.format = fmt;
            info.isRenderTarget = true;
            info.isUAV = false;
            info.bindless = true;
            info.forceBindless = true;
            info.samplerLinearFiltering = true;
            info.samplerAddressU = nri::AddressMode::CLAMP_TO_EDGE;
            info.samplerAddressV = nri::AddressMode::CLAMP_TO_EDGE;
            info.initialLayout = nri::Layout::SHADER_RESOURCE;
            info.initialAccess = nri::AccessBits::SHADER_RESOURCE;
            info.initialStages = nri::StageBits::COMPUTE_SHADER;
            return Texture::Create(info, name);
        };

        auto makeUAV = [&](nri::Format fmt, const char *name) -> Ref<Texture>
        {
            TextureCreateInfo info{};
            info.width = m_AtlasSize;
            info.height = m_AtlasSize;
            info.depth = 1;
            info.mipLevels = 1;
            info.arraySize = 1;
            info.sampleCount = 1;
            info.dimension = nri::TextureType::TEXTURE_2D;
            info.format = fmt;
            info.isRenderTarget = false;
            info.isUAV = true;
            info.bindless = true;
            info.forceBindless = true;
            info.samplerLinearFiltering = true;
            info.samplerAddressU = nri::AddressMode::CLAMP_TO_EDGE;
            info.samplerAddressV = nri::AddressMode::CLAMP_TO_EDGE;
            info.initialLayout = nri::Layout::SHADER_RESOURCE;
            info.initialAccess = nri::AccessBits::SHADER_RESOURCE;
            info.initialStages = nri::StageBits::COMPUTE_SHADER;
            return Texture::Create(info, name);
        };

        m_AlbedoAtlas = makeRT(nri::Format::RGBA8_UNORM, "[SCGI Atlas Albedo]");
        m_NormalAtlas = makeRT(nri::Format::RG8_UNORM, "[SCGI Atlas Normal]");
        m_EmissiveAtlas = makeRT(hdrRTFormat, "[SCGI Atlas Emissive]");
        m_DepthAtlas = makeRT(nri::Format::D16_UNORM, "[SCGI Atlas Depth]");

        m_DirectLightAtlas = makeUAV(hdrUAVFormat, "[SCGI Atlas DirectLight]");
        m_IndirectLightAtlas = makeUAV(hdrUAVFormat, "[SCGI Atlas IndirectLight]");
        m_FinalRadianceAtlas = makeUAV(hdrUAVFormat, "[SCGI Atlas FinalRadiance]");

        RenderTargetCreateInfo rtCI{};
        rtCI.width = m_AtlasSize;
        rtCI.height = m_AtlasSize;
        rtCI.sampleCount = 1;
        rtCI.attachments = {
            FramebufferAttachments{ "[SCGI Albedo]", nri::Format::RGBA8_UNORM, nri::Layout::COLOR_ATTACHMENT },
            FramebufferAttachments{ "[SCGI Normal]", nri::Format::RG8_UNORM, nri::Layout::COLOR_ATTACHMENT },
            FramebufferAttachments{ "[SCGI Emissive]", hdrRTFormat, nri::Layout::COLOR_ATTACHMENT },
            FramebufferAttachments{ "[SCGI Depth]", nri::Format::D16_UNORM, nri::Layout::DEPTH_STENCIL_ATTACHMENT },
        };
        rtCI.colorAttachmentOverrides = { m_AlbedoAtlas, m_NormalAtlas, m_EmissiveAtlas };
        rtCI.depthAttachmentOverride = m_DepthAtlas;
        m_CaptureRT = RenderTarget::Create(rtCI, "[SCGI Surface Cache Capture RT]");

        if (!m_LinearClampSampler)
        {
            nri::SamplerDesc sd{};
            sd.filters = { nri::Filter::LINEAR, nri::Filter::LINEAR, nri::Filter::LINEAR };
            sd.addressModes = { nri::AddressMode::CLAMP_TO_EDGE, nri::AddressMode::CLAMP_TO_EDGE, nri::AddressMode::CLAMP_TO_EDGE };
            sd.mipMax = 1.0f;
            dm->GetCoreInterface().CreateSampler(*dm->GetDevice(), sd, m_LinearClampSampler);
        }

        if (BindlessSystem::HasPendingWrites())
        {
            BindlessSystem::FlushPendingWrites();
        }

        m_Initialized = true;
        m_NeedsFullClear = true;
        m_LightingAtlasesNeedClear = true;
    }

    void SurfaceCacheAtlas::DestroyCaptureSlots()
    {
        auto *dm = DeviceManager::GetInstance();
        for (auto &frameSlots : m_CaptureSlots)
        {
            for (auto &slot : frameSlots)
            {
                slot.set0.reset();
                slot.terrainSet0.reset();
                slot.cameraCB.reset();
                slot.terrainCB.reset();
                if (dm && dm->GetDevice())
                {
                    const auto &nri = dm->GetCoreInterface();
                    if (slot.objectMapped && slot.objectBuffer)
                        nri.UnmapBuffer(*slot.objectBuffer);
                    if (slot.objectSRV)
                        nri.DestroyDescriptor(slot.objectSRV);
                    if (slot.objectBuffer)
                        nri.DestroyBuffer(slot.objectBuffer);
                }
                slot.objectMapped = nullptr;
                slot.objectSRV = nullptr;
                slot.objectBuffer = nullptr;
                slot.objectCapacity = 0u;
            }
        }
    }

    void SurfaceCacheAtlas::Shutdown()
    {
        auto *dm = DeviceManager::GetInstance();
        if (dm && dm->GetDevice())
        {
            GPUUploadSync::DeviceWaitIdle(dm->GetDevice());
        }

        DestroyCaptureSlots();
        m_CardPSOFront.reset();
        m_CardPSOBack.reset();
        m_CardPSONone.reset();
        m_TerrainCardPSO.reset();
        m_CardVS.reset();
        m_CardPS.reset();
        m_TerrainVS.reset();
        m_TerrainPS.reset();
        m_CaptureRT.reset();

        m_AlbedoAtlas.reset();
        m_NormalAtlas.reset();
        m_EmissiveAtlas.reset();
        m_DepthAtlas.reset();
        m_DirectLightAtlas.reset();
        m_IndirectLightAtlas.reset();
        m_FinalRadianceAtlas.reset();

        if (dm && dm->GetDevice() && m_LinearClampSampler)
        {
            dm->GetCoreInterface().DestroyDescriptor(m_LinearClampSampler);
            m_LinearClampSampler = nullptr;
        }

        m_Allocator.Reset();
        m_Initialized = false;
        m_NeedsFullClear = true;
        m_LightingAtlasesNeedClear = true;
        m_TerrainCardValid = false;
        m_LastCapturedCardIndices.clear();
    }

    void SurfaceCacheAtlas::Reset()
    {
        m_Allocator.Reset(m_AtlasSize);
        m_NeedsFullClear = true;
        m_LightingAtlasesNeedClear = true;
        m_TerrainCardValid = false;
        m_LastTerrainCardCenter = glm::vec3(1e9f);
        m_LastCaptureCount = 0u;
        m_LastCapturedCardIndices.clear();
    }

    void SurfaceCacheAtlas::Resize(uint32_t atlasSize, uint32_t maxTileSize)
    {
        const uint32_t safeSize = std::max(atlasSize, 512u);
        const uint32_t safeMaxTile = (maxTileSize <= 64u) ? 64u : 128u;
        if (safeSize == m_AtlasSize && safeMaxTile == m_MaxTileSize && m_Initialized)
            return;

        Shutdown();
        m_AtlasSize = safeSize;
        m_MaxTileSize = safeMaxTile;
        m_Allocator = SurfaceCachePageAllocator(m_AtlasSize, 32u, m_MaxTileSize);
        CreateAtlasTextures();
    }

    void SurfaceCacheAtlas::EnsurePipelines()
    {
        if (m_CardPSOFront && m_CardPSOBack && m_CardPSONone && m_TerrainCardPSO)
            return;

        if (!m_CaptureRT)
            return;

        if (!m_CardVS)
            m_CardVS = Shader::Create("resources/shaders/gi_sc_card_capture.vertex.hlsl", UMBRA_SHADER_TYPE_VERTEX, false);
        if (!m_CardPS)
            m_CardPS = Shader::Create("resources/shaders/gi_sc_card_capture.pixel.hlsl", UMBRA_SHADER_TYPE_PIXEL, false);
        if (!m_TerrainVS)
            m_TerrainVS = Shader::Create("resources/shaders/gi_sc_terrain_card.vertex.hlsl", UMBRA_SHADER_TYPE_VERTEX, false);
        if (!m_TerrainPS)
            m_TerrainPS = Shader::Create("resources/shaders/gi_sc_terrain_card.pixel.hlsl", UMBRA_SHADER_TYPE_PIXEL, false);

        if (m_CardVS && m_CardVS->IsValid() && m_CardPS && m_CardPS->IsValid())
        {
            BindingLayoutDesc set0Layout;
            set0Layout.SetRegisterSpace(0)
                .SetVisibility(nri::StageBits::VERTEX_SHADER | nri::StageBits::FRAGMENT_SHADER)
                .AddItem(BindingLayoutItem::PushConstants(0, sizeof(uint32_t)))
                .AddItem(BindingLayoutItem::ConstantBuffer(1))
                .AddItem(BindingLayoutItem::StructuredBufferSRV(2));

            const BindingLayoutDesc &matLayout = Renderer::GetBindingLayout(EBindingLayout::MATERIAL);
            const BindingLayoutDesc &bindlessLayout = BindlessSystem::GetBindingLayout();

            auto buildCardPSO = [&](nri::CullMode cull, const char *name) -> Ref<GraphicsPipeline>
            {
                GraphicsPipelineParams params{};
                params.cullMode = cull;
                params.enableBlend = false;
                params.enableDepthStencil = true;
                params.enableDepthTest = true;
                params.enableDepthWrite = true;
                params.depthFunc = nri::CompareOp::LESS_EQUAL;
                params.enableScissor = true;
                params.vertexStrideOverride = sizeof(VertexMeshStatic);

                Ref<GraphicsPipeline> pso = GraphicsPipeline::Create(name);
                pso->AddBindingLayout(set0Layout)
                    .AddBindingLayout(matLayout)
                    .AddBindingLayout(bindlessLayout)
                    .SetShaders({ m_CardVS, m_CardPS })
                    .Build(m_CaptureRT.get(), params);
                return pso;
            };

            if (!m_CardPSOFront) m_CardPSOFront = buildCardPSO(nri::CullMode::FRONT, "SCGI Card Capture Front");
            if (!m_CardPSOBack)  m_CardPSOBack  = buildCardPSO(nri::CullMode::BACK, "SCGI Card Capture Back");
            if (!m_CardPSONone)  m_CardPSONone  = buildCardPSO(nri::CullMode::NONE, "SCGI Card Capture None");
        }

        if (m_TerrainVS && m_TerrainVS->IsValid() && m_TerrainPS && m_TerrainPS->IsValid() && !m_TerrainCardPSO)
        {
            BindingLayoutDesc tLayout;
            tLayout.SetRegisterSpace(0)
                .SetVisibility(nri::StageBits::FRAGMENT_SHADER)
                .AddItem(BindingLayoutItem::ConstantBuffer(0))
                .AddItem(BindingLayoutItem::Sampler(0));

            const BindingLayoutDesc &bindlessLayout = BindlessSystem::GetBindingLayout();

            GraphicsPipelineParams params{};
            params.cullMode = nri::CullMode::NONE;
            params.enableBlend = false;
            params.enableDepthStencil = true;
            params.enableDepthTest = true;
            params.enableDepthWrite = true;
            params.depthFunc = nri::CompareOp::ALWAYS;
            params.enableScissor = true;

            m_TerrainCardPSO = GraphicsPipeline::Create("SCGI Terrain Card Capture");
            m_TerrainCardPSO->AddBindingLayout(tLayout)
                .AddBindingLayout(bindlessLayout)
                .SetShaders({ m_TerrainVS, m_TerrainPS })
                .Build(m_CaptureRT.get(), params);
        }
    }

    void SurfaceCacheAtlas::EnsureSlotObjectCapacity(CaptureSlot &slot, uint32_t count)
    {
        const uint32_t needed = std::max(count, 16u);
        if (slot.objectBuffer && slot.objectSRV && slot.objectMapped && slot.objectCapacity >= needed)
            return;

        auto *dm = DeviceManager::GetInstance();
        if (!dm || !dm->GetDevice())
            return;
        const auto &nri = dm->GetCoreInterface();

        if (slot.objectBuffer)
        {
            GPUUploadSync::DeviceWaitIdle(dm->GetDevice());
            if (slot.objectMapped) nri.UnmapBuffer(*slot.objectBuffer);
            if (slot.objectSRV) nri.DestroyDescriptor(slot.objectSRV);
            nri.DestroyBuffer(slot.objectBuffer);
            slot.objectBuffer = nullptr;
            slot.objectSRV = nullptr;
            slot.objectMapped = nullptr;
            slot.set0.reset();
        }

        const uint32_t cap = std::max(needed, slot.objectCapacity * 2u);
        const uint64_t bytes = static_cast<uint64_t>(cap) * sizeof(Mesh_GPUData);
        nri::BufferDesc bd{};
        bd.size = bytes;
        bd.structureStride = sizeof(Mesh_GPUData);
        bd.usage = nri::BufferUsageBits::SHADER_RESOURCE;
        if (nri.CreateCommittedBuffer(*dm->GetDevice(), nri::MemoryLocation::HOST_UPLOAD, 1.0f, bd, slot.objectBuffer) != nri::Result::SUCCESS)
            return;

        nri::BufferViewDesc vd{};
        vd.buffer = slot.objectBuffer;
        vd.type = nri::BufferView::STRUCTURED_BUFFER;
        vd.size = bytes;
        vd.structureStride = sizeof(Mesh_GPUData);
        if (nri.CreateBufferView(vd, slot.objectSRV) != nri::Result::SUCCESS)
            return;

        slot.objectMapped = static_cast<uint8_t *>(nri.MapBuffer(*slot.objectBuffer, 0, bytes));
        slot.objectCapacity = cap;
    }

    void SurfaceCacheAtlas::EnsureCaptureSlots()
    {
        for (auto &frameSlots : m_CaptureSlots)
        {
            for (auto &slot : frameSlots)
            {
                if (!slot.cameraCB)
                    slot.cameraCB = ConstantBuffer::Create(sizeof(CameraBufferData), true, 1, "[SCGI Card CamCB]");
                if (!slot.terrainCB)
                    slot.terrainCB = ConstantBuffer::Create(sizeof(TerrainCardCB), true, 1, "[SCGI Terrain CardCB]");
                EnsureSlotObjectCapacity(slot, 16u);

                if (m_CardPSOFront && slot.cameraCB && slot.objectSRV && !slot.set0)
                {
                    BindingSetDesc d;
                    d.AddItem(BindingSetItem::PushConstants(0, sizeof(uint32_t)));
                    d.AddItem(BindingSetItem::ConstantBuffer(1, slot.cameraCB->GetDescriptor()));
                    d.AddItem(BindingSetItem::StructuredBufferSRV(2, slot.objectSRV));
                    slot.set0 = BindingSet::Create("[SCGI Card Set0]", m_CardPSOFront->GetPipelineLayout(), 0, d);
                }

                if (m_TerrainCardPSO && slot.terrainCB && m_LinearClampSampler && !slot.terrainSet0)
                {
                    BindingSetDesc d;
                    d.AddItem(BindingSetItem::ConstantBuffer(0, slot.terrainCB->GetDescriptor()));
                    d.AddItem(BindingSetItem::Sampler(0, m_LinearClampSampler));
                    slot.terrainSet0 = BindingSet::Create("[SCGI Terrain Card Set0]", m_TerrainCardPSO->GetPipelineLayout(), 0, d);
                }
            }
        }
    }

    void SurfaceCacheAtlas::BeginFullClearIfNeeded(nri::CommandBuffer *cmd)
    {
        if (!m_NeedsFullClear || !m_CaptureRT)
            return;

        // Transition Phase 4 UAV lighting atlases out of UNDEFINED so debug mode 14
        // (RENDER_MODE_SCGI_RADIANCE) never samples an UNDEFINED-layout Vulkan image.
        auto *dm = DeviceManager::GetInstance();
        if (cmd && dm && dm->GetDevice())
        {
            const auto &nri = dm->GetCoreInterface();
            Ref<Texture> uavAtlases[3] = { m_DirectLightAtlas, m_IndirectLightAtlas, m_FinalRadianceAtlas };
            nri::TextureBarrierDesc preBarriers[3] = {};
            uint32_t count = 0;
            for (const Ref<Texture> &tex : uavAtlases)
            {
                if (!tex || !tex->GetHandle())
                    continue;
                preBarriers[count].texture = tex->GetHandle();
                preBarriers[count].before = (tex->GetCurrentLayout() == nri::Layout::UNDEFINED)
                    ? nri::AccessLayoutStage{ nri::AccessBits::NONE, nri::Layout::UNDEFINED, nri::StageBits::NONE }
                    : nri::AccessLayoutStage{ tex->GetCurrentAccess(), tex->GetCurrentLayout(), tex->GetCurrentStages() };
                preBarriers[count].after = {
                    nri::AccessBits::SHADER_RESOURCE_STORAGE,
                    nri::Layout::SHADER_RESOURCE_STORAGE,
                    nri::StageBits::CLEAR_STORAGE | nri::StageBits::COMPUTE_SHADER
                };
                preBarriers[count].mipNum = 1;
                preBarriers[count].layerNum = 1;
                preBarriers[count].planes = nri::PlaneBits::ALL;
                ++count;
            }
            if (count > 0)
            {
                nri::BarrierDesc bd{};
                bd.textures = preBarriers;
                bd.textureNum = count;
                nri.CmdBarrier(*cmd, bd);

                // Transition cleanly into SHADER_RESOURCE (note: ClearStorageDesc requires descriptorSet indices on D3D12,
                // while Vulkan allows layout transition + later Phase 4 compute overwrite).
                nri::TextureBarrierDesc postBarriers[3] = {};
                for (uint32_t i = 0; i < count; ++i)
                {
                    postBarriers[i] = preBarriers[i];
                    postBarriers[i].before = preBarriers[i].after;
                    postBarriers[i].after = {
                        nri::AccessBits::SHADER_RESOURCE,
                        nri::Layout::SHADER_RESOURCE,
                        nri::StageBits::COMPUTE_SHADER
                    };
                }
                bd.textures = postBarriers;
                bd.textureNum = count;
                nri.CmdBarrier(*cmd, bd);

                for (const Ref<Texture> &tex : uavAtlases)
                {
                    if (tex && tex->GetHandle())
                    {
                        tex->SetCurrentState(nri::Layout::SHADER_RESOURCE, nri::AccessBits::SHADER_RESOURCE,
                            nri::StageBits::COMPUTE_SHADER);
                    }
                }
            }
        }

        m_CaptureRT->SetClearColorAttachmentFloat(glm::vec4(0.0f), 0);
        m_CaptureRT->SetClearColorAttachmentFloat(glm::vec4(0.5f, 0.5f, 0.0f, 1.0f), 1);
        m_CaptureRT->SetClearColorAttachmentFloat(glm::vec4(0.0f), 2);
        m_CaptureRT->SetClearDepthAttachment(1.0f, 0);
        m_CaptureRT->BeginRendering(cmd, true, true);
        m_CaptureRT->EndRendering(cmd, true);
        m_NeedsFullClear = false;
    }

    void SurfaceCacheAtlas::UpdateAndCapture(
        nri::CommandBuffer *cmd,
        GPUSceneBuffer &gpuScene,
        Scene *scene,
        const glm::vec3 &cameraPos,
        uint64_t frameIndex,
        uint32_t frameSlot,
        uint32_t maxCapturesPerFrame)
    {
        IGN_PROFILE_FUNCTION();

        m_LastCaptureCount = 0u;
        m_LastCapturedCardIndices.clear();
        if (!cmd || !m_Initialized || !m_CaptureRT)
            return;

        EnsurePipelines();
        EnsureCaptureSlots();
        BeginFullClearIfNeeded(cmd);

        auto &cards = gpuScene.GetCards();
        const auto &instances = gpuScene.GetInstances();
        const auto &meta = gpuScene.GetInstanceMeta();

        // Build allocation requests for all active mesh cards
        std::vector<CardAllocationRequest> requests;
        requests.reserve(cards.size() + 1u);

        for (uint32_t i = 0; i < instances.size(); ++i)
        {
            const GPUSceneInstance &inst = instances[i];
            const SCGIInstanceMeta &im = meta[i];
            for (uint32_t c = 0; c < inst.meshCardCount; ++c)
            {
                const uint32_t cardIdx = inst.meshCardOffset + c;
                if (cardIdx >= cards.size())
                    break;
                const GPUCardDesc &gc = cards[cardIdx];
                const float dist = glm::distance(cameraPos, gc.worldCenter);
                const float area = (2.0f * gc.extentX) * (2.0f * gc.extentY);
                CardAllocationRequest req{};
                req.cardKey = MakeCardKey(im.entityUUID, c);
                req.instanceIndex = i;
                req.cardIndex = cardIdx;
                req.priority = area / std::max(dist * dist, 1.0f);
                req.desiredTileSize = ChooseCardTileSize(gc, dist);
                req.forceDirty = (gc.flags & kSCGICardFlagDirty) != 0u;
                req.isTerrain = false;
                requests.push_back(req);
            }
        }

        // Optional top-down terrain surface card (camera-centered 128x128 tile covering 64m x 64m)
        GPUTerrainSDFDesc &terrain = gpuScene.GetTerrainDescMutable();
        GPUCardDesc terrainCardDesc{};
        bool wantsTerrainCard = (terrain.valid != 0u);
        if (wantsTerrainCard)
        {
            const glm::vec3 snappedCenter(
                std::floor(cameraPos.x / 4.0f) * 4.0f,
                terrain.worldOrigin.y + terrain.maxHeight * 0.5f,
                std::floor(cameraPos.z / 4.0f) * 4.0f);
            const bool moved = !m_TerrainCardValid || glm::distance(snappedCenter, m_LastTerrainCardCenter) > 0.5f;

            terrainCardDesc.worldCenter = snappedCenter;
            terrainCardDesc.extentX = 32.0f;
            terrainCardDesc.extentY = 32.0f;
            terrainCardDesc.extentZ = std::max(terrain.maxHeight * 0.6f, 25.0f);
            terrainCardDesc.axisX = glm::vec3(1.0f, 0.0f, 0.0f);
            terrainCardDesc.axisY = glm::vec3(0.0f, 0.0f, -1.0f);
            terrainCardDesc.axisZ = glm::vec3(0.0f, 1.0f, 0.0f);
            terrainCardDesc.instanceIndex = kSCGIInvalidIndex;
            terrainCardDesc.flags = kSCGICardFlagTerrain | (moved ? kSCGICardFlagDirty : 0u);

            const uint32_t terrainCardIdx = static_cast<uint32_t>(cards.size());
            cards.push_back(terrainCardDesc);
            terrain.terrainCardIndex = terrainCardIdx;

            CardAllocationRequest treq{};
            treq.cardKey = kTerrainCardKey;
            treq.instanceIndex = kSCGIInvalidIndex;
            treq.cardIndex = terrainCardIdx;
            treq.priority = 1e9f;
            treq.desiredTileSize = 128u;
            treq.forceDirty = moved;
            treq.isTerrain = true;
            requests.push_back(treq);
        }

        const uint32_t clampedBudget = std::clamp(maxCapturesPerFrame, 1u, kMaxCapturesPerFrame);
        std::vector<CardCaptureTask> captureTasks;
        m_Allocator.UpdateAllocations(requests, frameIndex, clampedBudget, captureTasks);

        // Write resident page coordinates & UVs back to GPUCardDesc array
        for (const CardAllocationRequest &req : requests)
        {
            if (req.cardIndex >= cards.size())
                continue;
            if (const SurfaceCachePage *page = m_Allocator.Find(req.cardKey))
            {
                cards[req.cardIndex].atlasPagePacked = PackAtlasPage(true, page->sizeTier, page->tileX, page->tileY);
                m_Allocator.ComputeTileUVRect(*page, cards[req.cardIndex].atlasUVMin, cards[req.cardIndex].atlasUVSize);
            }
            else
            {
                cards[req.cardIndex].atlasPagePacked = 0u;
                cards[req.cardIndex].atlasUVMin = glm::vec2(0.0f);
                cards[req.cardIndex].atlasUVSize = glm::vec2(0.0f);
            }
        }
        gpuScene.UploadCards(frameSlot);

        if (captureTasks.empty() || !m_CardPSOFront || !m_CardPSOBack || !m_CardPSONone)
            return;

        const auto &nri = DeviceManager::GetInstance()->GetCoreInterface();
        auto &frameSlots = m_CaptureSlots[frameSlot % kFramesInFlight];

        m_CaptureRT->BeginRendering(cmd, false, false);

        for (uint32_t tIdx = 0; tIdx < static_cast<uint32_t>(captureTasks.size()) && tIdx < kMaxCapturesPerFrame; ++tIdx)
        {
            const CardCaptureTask &task = captureTasks[tIdx];
            if (task.cardIndex >= cards.size())
                continue;

            const GPUCardDesc &card = cards[task.cardIndex];
            CaptureSlot &slot = frameSlots[tIdx];

            // Clear only this tile's rect inside the persistent 2048x2048 atlas
            nri::ClearAttachmentDesc clears[4] = {};
            clears[0].planes = nri::PlaneBits::COLOR;
            clears[0].colorAttachmentIndex = 0;
            clears[0].value.color.f = { 0.0f, 0.0f, 0.0f, 0.0f };
            clears[1].planes = nri::PlaneBits::COLOR;
            clears[1].colorAttachmentIndex = 1;
            clears[1].value.color.f = { 0.5f, 0.5f, 0.0f, 1.0f };
            clears[2].planes = nri::PlaneBits::COLOR;
            clears[2].colorAttachmentIndex = 2;
            clears[2].value.color.f = { 0.0f, 0.0f, 0.0f, 0.0f };
            clears[3].planes = nri::PlaneBits::DEPTH;
            clears[3].value.depthStencil.depth = 1.0f;

            nri::Rect clearRect{};
            clearRect.x = static_cast<int16_t>(task.tileX);
            clearRect.y = static_cast<int16_t>(task.tileY);
            clearRect.width = static_cast<nri::Dim_t>(task.tileSize);
            clearRect.height = static_cast<nri::Dim_t>(task.tileSize);
            nri.CmdClearAttachments(*cmd, clears, 4, &clearRect, 1);

            nri::Viewport vp{};
            vp.x = static_cast<float>(task.tileX);
            vp.y = static_cast<float>(task.tileY);
            vp.width = static_cast<float>(task.tileSize);
            vp.height = static_cast<float>(task.tileSize);
            vp.depthMin = 0.0f;
            vp.depthMax = 1.0f;
            nri.CmdSetViewports(*cmd, &vp, 1);
            nri.CmdSetScissors(*cmd, &clearRect, 1);

            if (task.isTerrain && m_TerrainCardPSO && slot.terrainSet0 && slot.terrainCB)
            {
                TerrainCardCB tcb{};
                tcb.cardCenter = card.worldCenter;
                tcb.extentZ = card.extentZ;
                tcb.cardExtentXY = glm::vec2(card.extentX, card.extentY);
                tcb.terrainOrigin = terrain.worldOrigin;
                tcb.terrainWorldSize = terrain.worldSize;
                tcb.terrainMaxHeight = terrain.maxHeight;
                tcb.heightmapTexIndex = terrain.heightmapTexIndex;
                tcb.splat0TexIndex = terrain.splat0TexIndex;
                tcb.splat1TexIndex = terrain.splat1TexIndex;
                slot.terrainCB->SetData(&tcb, sizeof(tcb));

                nri.CmdSetPipelineLayout(*cmd, nri::BindPoint::GRAPHICS, *m_TerrainCardPSO->GetPipelineLayout());
                nri.CmdSetPipeline(*cmd, *m_TerrainCardPSO->GetHandle());
                nri::SetDescriptorSetDesc set0Desc = { 0, slot.terrainSet0->GetHandle(), nri::BindPoint::GRAPHICS };
                nri.CmdSetDescriptorSet(*cmd, set0Desc);
                if (nri::DescriptorSet *bindlessSet = BindlessSystem::GetDescriptorSet())
                {
                    nri::SetDescriptorSetDesc set1Desc = { 1, bindlessSet, nri::BindPoint::GRAPHICS };
                    nri.CmdSetDescriptorSet(*cmd, set1Desc);
                }
                nri.CmdDraw(*cmd, { 3u, 1u, 0u, 0u });

                m_LastTerrainCardCenter = card.worldCenter;
                m_TerrainCardValid = true;
                m_LastCapturedCardIndices.push_back(task.cardIndex);
                ++m_LastCaptureCount;
                continue;
            }

            if (task.instanceIndex >= instances.size() || !slot.set0 || !slot.cameraCB)
                continue;

            const GPUSceneInstance &gpuInst = instances[task.instanceIndex];
            const SCGIInstanceMeta &im = meta[task.instanceIndex];
            if (!im.mesh)
                continue;

            // Orthographic camera looking inward along -axisZ with Vulkan Y-flip (matches SceneCaptureRenderer)
            const glm::vec3 eye = card.worldCenter + card.axisZ * card.extentZ;
            const glm::mat4 cardView = glm::lookAt(eye, card.worldCenter, card.axisY);
            glm::mat4 cardProj = glm::orthoZO(-card.extentX, card.extentX, -card.extentY, card.extentY, 0.0f, 2.0f * card.extentZ);
            cardProj[1][1] *= -1.0f;

            CameraBufferData camData{ cardProj, cardView, glm::vec4(eye, 1.0f) };
            slot.cameraCB->SetData(&camData, sizeof(camData));

            const auto &submeshes = im.mesh->GetMeshInstances();
            if (submeshes.empty())
                continue;

            EnsureSlotObjectCapacity(slot, static_cast<uint32_t>(submeshes.size()));
            if (!slot.objectMapped)
                continue;

            auto *am = AssetManager::GetInstance();
            nri.CmdSetPipelineLayout(*cmd, nri::BindPoint::GRAPHICS, *m_CardPSOFront->GetPipelineLayout());
            nri::SetDescriptorSetDesc set0Desc = { 0, slot.set0->GetHandle(), nri::BindPoint::GRAPHICS };
            nri.CmdSetDescriptorSet(*cmd, set0Desc);
            if (nri::DescriptorSet *bindlessSet = BindlessSystem::GetDescriptorSet())
            {
                nri::SetDescriptorSetDesc set2Desc = { 2, bindlessSet, nri::BindPoint::GRAPHICS };
                nri.CmdSetDescriptorSet(*cmd, set2Desc);
            }

            uint32_t objCursor = 0u;
            for (size_t sIdx = 0; sIdx < submeshes.size(); ++sIdx)
            {
                const auto &sub = submeshes[sIdx];
                if (!sub || !sub->GetPrimitive())
                    continue;
                auto &prim = sub->GetPrimitive();
                if (!prim->vertexBuffer || !prim->indexBuffer || prim->indices.empty())
                    continue;

                AssetHandle matHandle = sub->GetMaterialAssetHandle();
                if (im.component && sIdx < im.component->materialOverrides.size() && im.component->materialOverrides[sIdx] != AssetHandle(0))
                    matHandle = im.component->materialOverrides[sIdx];

                Ref<Material> mat = (matHandle != AssetHandle(0) && am) ? am->GetAsset<Material>(matHandle) : nullptr;
                if (!mat)
                    mat = Renderer::GetDefaultMaterial();
                if (!mat || !mat->UpdateBindingSet(nullptr, nullptr) || !mat->GetBindingSet())
                    continue;

                const glm::mat4 worldM = gpuInst.worldMatrix * sub->global;
                Mesh_GPUData obj{};
                obj.transformation = worldM;
                obj.normal = glm::transpose(glm::inverse(worldM));
                obj.objectID = gpuInst.entityId;
                obj.receiveShadow = 1u;
                std::memcpy(slot.objectMapped + static_cast<size_t>(objCursor) * sizeof(Mesh_GPUData), &obj, sizeof(Mesh_GPUData));

                const nri::CullMode invertedCull = InvertCullModeForYFlip(
                    (mat->GetType() == MaterialType::Transparent) ? nri::CullMode::NONE : nri::CullMode::BACK);
                GraphicsPipeline *pso = (invertedCull == nri::CullMode::FRONT)
                    ? m_CardPSOFront.get()
                    : ((invertedCull == nri::CullMode::BACK) ? m_CardPSOBack.get() : m_CardPSONone.get());
                nri.CmdSetPipeline(*cmd, *pso->GetHandle());

                nri::SetDescriptorSetDesc set1Desc = { 1, mat->GetBindingSet()->GetHandle(), nri::BindPoint::GRAPHICS };
                nri.CmdSetDescriptorSet(*cmd, set1Desc);

                nri::SetRootConstantsDesc rc{};
                rc.rootConstantIndex = 0;
                rc.data = &objCursor;
                rc.size = sizeof(uint32_t);
                rc.bindPoint = nri::BindPoint::GRAPHICS;
                nri.CmdSetRootConstants(*cmd, rc);

                nri::VertexBufferDesc vbDesc{};
                vbDesc.buffer = prim->vertexBuffer->GetHandle();
                vbDesc.offset = 0;
                nri.CmdSetVertexBuffers(*cmd, 0, &vbDesc, 1);
                nri.CmdSetIndexBuffer(*cmd, *prim->indexBuffer->GetHandle(), 0, nri::IndexType::UINT32);
                nri.CmdDrawIndexed(*cmd, { static_cast<uint32_t>(prim->indices.size()), 1u, 0u, 0, 0u });

                ++objCursor;
            }

            m_LastCapturedCardIndices.push_back(task.cardIndex);
            ++m_LastCaptureCount;
        }

        m_CaptureRT->EndRendering(cmd, true);
    }
}
