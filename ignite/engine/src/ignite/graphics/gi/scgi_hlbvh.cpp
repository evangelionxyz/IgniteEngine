// Copyright (c) 2026 Evangelion Manuhutu

#include "ignite_pch.hpp"

#include "scgi_hlbvh.hpp"
#include "ignite/core/device/device_manager.hpp"
#include "ignite/core/profiler/profiler.hpp"
#include "ignite/graphics/binding_cache.hpp"
#include "ignite/graphics/gpu_upload_sync.hpp"
#include "ignite/graphics/shader.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <numeric>

namespace ignite
{
    namespace
    {
        struct TriBuildInfo
        {
            glm::vec3 bMin{ 0.0f };
            glm::vec3 bMax{ 0.0f };
            glm::vec3 centroid{ 0.0f };
        };

        void ComputeRangeBounds(
            const std::vector<TriBuildInfo> &tris,
            const std::vector<uint32_t> &triIdx,
            uint32_t start,
            uint32_t count,
            glm::vec3 &outMin,
            glm::vec3 &outMax,
            glm::vec3 &outCentMin,
            glm::vec3 &outCentMax)
        {
            outMin = glm::vec3(1e30f);
            outMax = glm::vec3(-1e30f);
            outCentMin = glm::vec3(1e30f);
            outCentMax = glm::vec3(-1e30f);
            for (uint32_t i = 0u; i < count; ++i)
            {
                const TriBuildInfo &t = tris[triIdx[start + i]];
                outMin = glm::min(outMin, t.bMin);
                outMax = glm::max(outMax, t.bMax);
                outCentMin = glm::min(outCentMin, t.centroid);
                outCentMax = glm::max(outCentMax, t.centroid);
            }
        }

        float SurfaceArea(const glm::vec3 &bMin, const glm::vec3 &bMax)
        {
            const glm::vec3 e = glm::max(bMax - bMin, glm::vec3(0.0f));
            return 2.0f * (e.x * e.y + e.y * e.z + e.z * e.x);
        }

        void SubdivideNode(
            uint32_t nodeIdx,
            const std::vector<TriBuildInfo> &tris,
            std::vector<uint32_t> &triIdx,
            std::vector<SCGIBVHNode> &nodes)
        {
            SCGIBVHNode &node = nodes[nodeIdx];
            if (node.triCount <= 4u)
                return;

            glm::vec3 bMin, bMax, cMin, cMax;
            ComputeRangeBounds(tris, triIdx, node.leftFirst, node.triCount, bMin, bMax, cMin, cMax);
            const glm::vec3 cExt = cMax - cMin;

            int bestAxis = -1;
            float bestPos = 0.0f;
            float bestCost = 1e30f;
            constexpr int kBins = 8;

            for (int axis = 0; axis < 3; ++axis)
            {
                if (cExt[axis] < 1e-5f)
                    continue;

                struct Bin
                {
                    glm::vec3 bMin{ 1e30f };
                    glm::vec3 bMax{ -1e30f };
                    uint32_t count = 0u;
                };
                std::array<Bin, kBins> bins{};
                const float scale = static_cast<float>(kBins) / cExt[axis];

                for (uint32_t i = 0u; i < node.triCount; ++i)
                {
                    const TriBuildInfo &t = tris[triIdx[node.leftFirst + i]];
                    const int binIdx = std::clamp(static_cast<int>((t.centroid[axis] - cMin[axis]) * scale), 0, kBins - 1);
                    bins[binIdx].count++;
                    bins[binIdx].bMin = glm::min(bins[binIdx].bMin, t.bMin);
                    bins[binIdx].bMax = glm::max(bins[binIdx].bMax, t.bMax);
                }

                std::array<float, kBins - 1> leftArea{};
                std::array<uint32_t, kBins - 1> leftCount{};
                std::array<float, kBins - 1> rightArea{};
                std::array<uint32_t, kBins - 1> rightCount{};

                glm::vec3 lMin(1e30f), lMax(-1e30f);
                uint32_t lCnt = 0u;
                for (int i = 0; i < kBins - 1; ++i)
                {
                    if (bins[i].count > 0u)
                    {
                        lCnt += bins[i].count;
                        lMin = glm::min(lMin, bins[i].bMin);
                        lMax = glm::max(lMax, bins[i].bMax);
                    }
                    leftCount[i] = lCnt;
                    leftArea[i] = (lCnt > 0u) ? SurfaceArea(lMin, lMax) : 0.0f;
                }

                glm::vec3 rMin(1e30f), rMax(-1e30f);
                uint32_t rCnt = 0u;
                for (int i = kBins - 1; i > 0; --i)
                {
                    if (bins[i].count > 0u)
                    {
                        rCnt += bins[i].count;
                        rMin = glm::min(rMin, bins[i].bMin);
                        rMax = glm::max(rMax, bins[i].bMax);
                    }
                    rightCount[i - 1] = rCnt;
                    rightArea[i - 1] = (rCnt > 0u) ? SurfaceArea(rMin, rMax) : 0.0f;
                }

                const float binWidth = cExt[axis] / static_cast<float>(kBins);
                for (int i = 0; i < kBins - 1; ++i)
                {
                    if (leftCount[i] == 0u || rightCount[i] == 0u)
                        continue;
                    const float cost = static_cast<float>(leftCount[i]) * leftArea[i]
                        + static_cast<float>(rightCount[i]) * rightArea[i];
                    if (cost < bestCost)
                    {
                        bestCost = cost;
                        bestAxis = axis;
                        bestPos = cMin[axis] + binWidth * static_cast<float>(i + 1);
                    }
                }
            }

            const float parentCost = static_cast<float>(node.triCount) * SurfaceArea(node.boundsMin, node.boundsMax);
            if (bestAxis < 0 || (node.triCount <= 8u && bestCost >= parentCost))
                return;

            const uint32_t start = node.leftFirst;
            const uint32_t end = start + node.triCount;
            uint32_t mid = start;
            for (uint32_t i = start; i < end; ++i)
            {
                if (tris[triIdx[i]].centroid[bestAxis] < bestPos)
                {
                    std::swap(triIdx[i], triIdx[mid]);
                    ++mid;
                }
            }
            if (mid == start || mid == end)
            {
                mid = start + node.triCount / 2u;
            }

            const uint32_t leftCount = mid - start;
            const uint32_t rightCount = end - mid;

            const uint32_t leftIdx = static_cast<uint32_t>(nodes.size());
            const uint32_t rightIdx = leftIdx + 1u;
            nodes.emplace_back();
            nodes.emplace_back();

            glm::vec3 lMin, lMax, lCMin, lCMax;
            ComputeRangeBounds(tris, triIdx, start, leftCount, lMin, lMax, lCMin, lCMax);
            nodes[leftIdx].boundsMin = lMin;
            nodes[leftIdx].boundsMax = lMax;
            nodes[leftIdx].leftFirst = start;
            nodes[leftIdx].triCount = leftCount;

            glm::vec3 rMin, rMax, rCMin, rCMax;
            ComputeRangeBounds(tris, triIdx, mid, rightCount, rMin, rMax, rCMin, rCMax);
            nodes[rightIdx].boundsMin = rMin;
            nodes[rightIdx].boundsMax = rMax;
            nodes[rightIdx].leftFirst = mid;
            nodes[rightIdx].triCount = rightCount;

            // Update parent (re-fetch reference after vector growth)
            nodes[nodeIdx].leftFirst = leftIdx;
            nodes[nodeIdx].triCount = 0u;

            SubdivideNode(leftIdx, tris, triIdx, nodes);
            SubdivideNode(rightIdx, tris, triIdx, nodes);
        }

        void BarrierBuffer(
            const nri::CoreInterface &nri,
            nri::CommandBuffer *cmd,
            nri::Buffer *buf,
            nri::AccessBits before,
            nri::AccessBits after)
        {
            if (!cmd || !buf)
                return;
            nri::BufferBarrierDesc b{};
            b.buffer = buf;
            b.before = { before, nri::StageBits::COMPUTE_SHADER };
            b.after = { after, nri::StageBits::COMPUTE_SHADER };
            nri::BarrierDesc bd{};
            bd.buffers = &b;
            bd.bufferNum = 1;
            nri.CmdBarrier(*cmd, bd);
        }
    }

    SCGIHLBVH::~SCGIHLBVH()
    {
        Shutdown();
    }

    void SCGIHLBVH::BuildMeshBLAS(
        const std::vector<SCGIVertex> &verts,
        const std::vector<uint32_t> &indices,
        std::vector<SCGIBVHNode> &outNodes,
        std::vector<uint32_t> &outTriIndices)
    {
        outNodes.clear();
        outTriIndices.clear();
        const uint32_t triCount = static_cast<uint32_t>(indices.size() / 3u);
        if (verts.empty() || triCount == 0u)
            return;

        std::vector<TriBuildInfo> tris(triCount);
        outTriIndices.resize(triCount);
        glm::vec3 rootMin(1e30f), rootMax(-1e30f);

        for (uint32_t t = 0u; t < triCount; ++t)
        {
            const uint32_t i0 = indices[t * 3u + 0u];
            const uint32_t i1 = indices[t * 3u + 1u];
            const uint32_t i2 = indices[t * 3u + 2u];
            const glm::vec3 p0 = (i0 < verts.size()) ? verts[i0].pos : glm::vec3(0.0f);
            const glm::vec3 p1 = (i1 < verts.size()) ? verts[i1].pos : glm::vec3(0.0f);
            const glm::vec3 p2 = (i2 < verts.size()) ? verts[i2].pos : glm::vec3(0.0f);

            TriBuildInfo info{};
            info.bMin = glm::min(p0, glm::min(p1, p2));
            info.bMax = glm::max(p0, glm::max(p1, p2));
            info.centroid = (p0 + p1 + p2) * (1.0f / 3.0f);
            tris[t] = info;
            outTriIndices[t] = t;
            rootMin = glm::min(rootMin, info.bMin);
            rootMax = glm::max(rootMax, info.bMax);
        }

        outNodes.reserve(triCount * 2u);
        SCGIBVHNode root{};
        root.boundsMin = rootMin;
        root.boundsMax = rootMax;
        root.leftFirst = 0u;
        root.triCount = triCount;
        outNodes.push_back(root);

        SubdivideNode(0u, tris, outTriIndices, outNodes);
    }

    float SCGIHLBVH::BuildEmissiveCDF(std::vector<SCGIEmissiveTriGPU> &tris)
    {
        if (tris.empty())
            return 0.0f;

        float totalPower = 0.0f;
        for (auto &t : tris)
        {
            const float lum = glm::max(0.0f, 0.2126f * t.radiance.r + 0.7152f * t.radiance.g + 0.0722f * t.radiance.b);
            totalPower += glm::max(t.area, 0.0f) * lum;
        }
        if (totalPower <= 1e-8f)
        {
            const float uniformPdf = 1.0f / static_cast<float>(tris.size());
            float accum = 0.0f;
            for (size_t i = 0; i < tris.size(); ++i)
            {
                accum += uniformPdf;
                tris[i].pdf = uniformPdf;
                tris[i].cdf = (i + 1 == tris.size()) ? 1.0f : accum;
            }
            return 0.0f;
        }

        float accum = 0.0f;
        for (size_t i = 0; i < tris.size(); ++i)
        {
            const float lum = glm::max(0.0f, 0.2126f * tris[i].radiance.r + 0.7152f * tris[i].radiance.g + 0.0722f * tris[i].radiance.b);
            const float pdf = (glm::max(tris[i].area, 0.0f) * lum) / totalPower;
            accum += pdf;
            tris[i].pdf = pdf;
            tris[i].cdf = (i + 1 == tris.size()) ? 1.0f : accum;
        }
        return totalPower;
    }

    void SCGIHLBVH::DestroyBuffers()
    {
        auto *dm = DeviceManager::GetInstance();
        if (dm && dm->GetDevice())
        {
            const auto &nri = dm->GetCoreInterface();
            auto dd = [&](nri::Descriptor *&d) { if (d) { nri.DestroyDescriptor(d); d = nullptr; } };
            auto db = [&](nri::Buffer *&b) { if (b) { nri.DestroyBuffer(b); b = nullptr; } };
            dd(m_MortonCodesUAV);
            db(m_MortonCodesBuffer);
            dd(m_SortedIndicesUAV);
            db(m_SortedIndicesBuffer);
            dd(m_TLASNodesSRV);
            dd(m_TLASNodesUAV);
            db(m_TLASNodesBuffer);
            dd(m_RefitFlagsUAV);
            db(m_RefitFlagsBuffer);
        }
    }

    void SCGIHLBVH::Shutdown()
    {
        auto *dm = DeviceManager::GetInstance();
        if (dm && dm->GetDevice())
        {
            GPUUploadSync::DeviceWaitIdle(dm->GetDevice());
            BindingCache::Clear();
            DestroyBuffers();
            const auto &nri = dm->GetCoreInterface();
            if (m_Pipeline) { nri.DestroyPipeline(m_Pipeline); m_Pipeline = nullptr; }
            if (m_PipelineLayout)
            {
                BindingSet::OnPipelineLayoutDestroyed(m_PipelineLayout);
                nri.DestroyPipelineLayout(m_PipelineLayout);
                m_PipelineLayout = nullptr;
            }
        }
        for (auto &slot : m_StageCBs)
            slot.clear();
        m_CBSlot = 0u;
        m_Shader.reset();
    }

    void SCGIHLBVH::EnsureResources()
    {
        if (m_TLASNodesSRV)
            return;

        auto *dm = DeviceManager::GetInstance();
        if (!dm || !dm->GetDevice())
            return;
        const auto &nri = dm->GetCoreInterface();
        nri::Device *device = dm->GetDevice();

        auto makeBuf = [&](uint64_t bytes, uint32_t stride, nri::BufferUsageBits usage, const char *name,
            nri::Buffer *&outBuf, nri::Descriptor *&outUAV, nri::Descriptor **outSRV = nullptr)
        {
            nri::BufferDesc bd{};
            bd.size = bytes;
            bd.structureStride = stride;
            bd.usage = usage;
            if (nri.CreateCommittedBuffer(*device, nri::MemoryLocation::DEVICE, 1.0f, bd, outBuf) != nri::Result::SUCCESS)
                return;
            nri.SetDebugName(reinterpret_cast<nri::Object *>(outBuf), name);

            nri::BufferViewDesc ud{};
            ud.buffer = outBuf;
            ud.type = nri::BufferView::STORAGE_STRUCTURED_BUFFER;
            ud.size = bytes;
            ud.structureStride = stride;
            nri.CreateBufferView(ud, outUAV);

            if (outSRV)
            {
                nri::BufferViewDesc sd{};
                sd.buffer = outBuf;
                sd.type = nri::BufferView::STRUCTURED_BUFFER;
                sd.size = bytes;
                sd.structureStride = stride;
                nri.CreateBufferView(sd, *outSRV);
            }
        };

        makeBuf(kMaxTLASInstances * sizeof(uint32_t), sizeof(uint32_t),
            nri::BufferUsageBits::SHADER_RESOURCE_STORAGE, "[SCGI HLBVH Morton]",
            m_MortonCodesBuffer, m_MortonCodesUAV);
        makeBuf(kMaxTLASInstances * sizeof(uint32_t), sizeof(uint32_t),
            nri::BufferUsageBits::SHADER_RESOURCE_STORAGE, "[SCGI HLBVH Indices]",
            m_SortedIndicesBuffer, m_SortedIndicesUAV);
        makeBuf((kMaxTLASInstances * 2u) * sizeof(SCGITLASNode), sizeof(SCGITLASNode),
            nri::BufferUsageBits::SHADER_RESOURCE | nri::BufferUsageBits::SHADER_RESOURCE_STORAGE, "[SCGI HLBVH TLASNodes]",
            m_TLASNodesBuffer, m_TLASNodesUAV, &m_TLASNodesSRV);
        makeBuf(kMaxTLASInstances * sizeof(uint32_t), sizeof(uint32_t),
            nri::BufferUsageBits::SHADER_RESOURCE_STORAGE, "[SCGI HLBVH RefitFlags]",
            m_RefitFlagsBuffer, m_RefitFlagsUAV);
    }

    void SCGIHLBVH::EnsurePipeline()
    {
        if (m_Pipeline)
            return;

        auto *dm = DeviceManager::GetInstance();
        if (!dm || !dm->GetDevice())
            return;
        const auto &nri = dm->GetCoreInterface();
        nri::Device *device = dm->GetDevice();

        if (!m_Shader)
            m_Shader = Shader::Create("resources/shaders/scgi_hlbvh_build.compute.hlsl", UMBRA_SHADER_TYPE_COMPUTE, false);

        if (!m_PipelineLayout)
        {
            m_Layout = {};
            m_Layout.SetRegisterSpace(0)
                .SetVisibility(nri::StageBits::COMPUTE_SHADER)
                .AddItem(BindingLayoutItem::VolatileConstantBuffer(0))
                .AddItem(BindingLayoutItem::StructuredBufferSRV(0))
                .AddItem(BindingLayoutItem::StructuredBufferUAV(0))
                .AddItem(BindingLayoutItem::StructuredBufferUAV(1))
                .AddItem(BindingLayoutItem::StructuredBufferUAV(2))
                .AddItem(BindingLayoutItem::StructuredBufferUAV(3));
            m_PipelineLayout = m_Layout.CreatePipelineLayout(nri::StageBits::COMPUTE_SHADER, device);
        }

        if (!m_Pipeline && m_PipelineLayout && m_Shader && m_Shader->IsValid())
        {
            nri::ComputePipelineDesc desc{};
            desc.pipelineLayout = m_PipelineLayout;
            desc.shader = m_Shader->GetShaderDesc();
            nri.CreateComputePipeline(*device, desc, m_Pipeline);
        }
    }

    bool SCGIHLBVH::BuildTLAS(
        nri::CommandBuffer *cmd,
        nri::Descriptor *instanceAABBSRV,
        uint32_t instanceCount,
        const glm::vec3 &sceneBoundsMin,
        const glm::vec3 &sceneBoundsMax)
    {
        IGN_PROFILE_FUNCTION();
        if (!cmd || !instanceAABBSRV)
            return false;

        EnsureResources();
        EnsurePipeline();
        if (!m_Pipeline || !m_PipelineLayout || !m_TLASNodesSRV || !m_TLASNodesUAV)
            return false;

        const uint32_t count = std::min(instanceCount, kMaxTLASInstances);
        uint32_t padded = 1u;
        while (padded < std::max(count, 2u))
            padded <<= 1u;
        padded = std::min(padded, kMaxTLASInstances);

        const auto &nri = DeviceManager::GetInstance()->GetCoreInterface();
        const glm::vec3 extent = glm::max(sceneBoundsMax - sceneBoundsMin, glm::vec3(1e-3f));
        const glm::vec3 invExt = glm::vec3(1.0f) / extent;

        // Ensure enough per-stage volatile CBs (init + morton + bitonic passes + karras + refit)
        uint32_t sortPasses = 0u;
        for (uint32_t k = 2u; k <= padded; k <<= 1u)
            for (uint32_t j = k >> 1u; j > 0u; j >>= 1u)
                ++sortPasses;
        const uint32_t totalStages = 4u + sortPasses;
        m_CBSlot = (m_CBSlot + 1u) % kCBSlots;
        auto &stageCBs = m_StageCBs[m_CBSlot];
        while (stageCBs.size() < totalStages)
        {
            stageCBs.push_back(ConstantBuffer::Create(sizeof(HLBVHCB), true, 1, "[SCGI HLBVH StageCB]"));
        }

        // Transition TLAS nodes to UAV write
        BarrierBuffer(nri, cmd, m_TLASNodesBuffer, nri::AccessBits::SHADER_RESOURCE, nri::AccessBits::SHADER_RESOURCE_STORAGE);

        nri.CmdSetPipelineLayout(*cmd, nri::BindPoint::COMPUTE, *m_PipelineLayout);
        nri.CmdSetPipeline(*cmd, *m_Pipeline);

        uint32_t stageCursor = 0u;
        auto dispatchStage = [&](uint32_t mode, uint32_t j, uint32_t k, uint32_t numThreads)
        {
            Ref<ConstantBuffer> &cbObj = stageCBs[stageCursor++];
            HLBVHCB cb{};
            cb.sceneMin = glm::vec4(sceneBoundsMin, 0.0f);
            cb.sceneInvSize = glm::vec4(invExt, 0.0f);
            cb.stageParams = glm::uvec4(mode, j, k, 0u);
            cb.counts = glm::uvec4(count, padded, 0u, 0u);
            cbObj->SetData(&cb, sizeof(cb));

            BindingSetDesc bsDesc;
            bsDesc.AddItem(BindingSetItem::ConstantBuffer(0, cbObj->GetDescriptor()));
            bsDesc.AddItem(BindingSetItem::StructuredBufferSRV(0, instanceAABBSRV));
            bsDesc.AddItem(BindingSetItem::StructuredBufferUAV(0, m_MortonCodesUAV));
            bsDesc.AddItem(BindingSetItem::StructuredBufferUAV(1, m_SortedIndicesUAV));
            bsDesc.AddItem(BindingSetItem::StructuredBufferUAV(2, m_TLASNodesUAV));
            bsDesc.AddItem(BindingSetItem::StructuredBufferUAV(3, m_RefitFlagsUAV));
            Ref<BindingSet> bs = BindingCache::GetOrCreateBindingSet(bsDesc, m_PipelineLayout, 0, "SCGI HLBVH Build");
            if (bs && bs->GetHandle())
            {
                nri::SetDescriptorSetDesc set0Desc = { 0, bs->GetHandle(), nri::BindPoint::COMPUTE };
                nri.CmdSetDescriptorSet(*cmd, set0Desc);
                nri.CmdDispatch(*cmd, { std::max(1u, (numThreads + 63u) / 64u), 1u, 1u });
            }
        };

        auto syncUAVs = [&]()
        {
            nri::BufferBarrierDesc bs[4]{};
            nri::Buffer *bufs[4] = { m_MortonCodesBuffer, m_SortedIndicesBuffer, m_TLASNodesBuffer, m_RefitFlagsBuffer };
            for (int i = 0; i < 4; ++i)
            {
                bs[i].buffer = bufs[i];
                bs[i].before = { nri::AccessBits::SHADER_RESOURCE_STORAGE, nri::StageBits::COMPUTE_SHADER };
                bs[i].after = { nri::AccessBits::SHADER_RESOURCE_STORAGE, nri::StageBits::COMPUTE_SHADER };
            }
            nri::BarrierDesc bd{};
            bd.buffers = bs;
            bd.bufferNum = 4;
            nri.CmdBarrier(*cmd, bd);
        };

        // Sync prior-frame UAV reads/writes across MortonCodes, SortedIndices, TLASNodes, RefitFlags
        syncUAVs();

        // Stage 4: Handle 0 or 1 instance trivially, else full HLBVH
        if (count <= 1u)
        {
            dispatchStage(4u, 0u, 0u, 1u);
            m_RootNodeIndex = 0u;
            BarrierBuffer(nri, cmd, m_TLASNodesBuffer, nri::AccessBits::SHADER_RESOURCE_STORAGE, nri::AccessBits::SHADER_RESOURCE);
            return true;
        }

        // Stage 0: Generate Morton codes & clear refit flags
        dispatchStage(0u, 0u, 0u, padded);
        syncUAVs();

        // Stage 1: Bitonic sort (power of 2)
        for (uint32_t k = 2u; k <= padded; k <<= 1u)
        {
            for (uint32_t j = k >> 1u; j > 0u; j >>= 1u)
            {
                dispatchStage(1u, j, k, padded);
                syncUAVs();
            }
        }

        // Stage 2: Karras (2012) parallel binary radix tree construction
        dispatchStage(2u, 0u, 0u, count);
        syncUAVs();

        // Stage 3: Bottom-up atomic AABB refit from leaves to root (node 0)
        dispatchStage(3u, 0u, 0u, count);

        m_RootNodeIndex = 0u;
        BarrierBuffer(nri, cmd, m_TLASNodesBuffer, nri::AccessBits::SHADER_RESOURCE_STORAGE, nri::AccessBits::SHADER_RESOURCE);
        return true;
    }
}
