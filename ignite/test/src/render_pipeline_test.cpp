// Copyright (c) 2026 Evangelion Manuhutu

#include <gtest/gtest.h>

#include "ignite/graphics/render_graph.hpp"

#include <string>
#include <vector>

TEST(RenderPipelineTest, TransientBufferAliasingAndTopologicalSort)
{
    ignite::RenderGraph rg;
    ignite::RenderGraphResourcePool pool;

    ignite::RGBufferDesc bufDesc;
    bufDesc.size = 4096;
    bufDesc.structureStride = 16;
    bufDesc.usage = nri::BufferUsageBits::SHADER_RESOURCE_STORAGE;

    auto bufA = rg.CreateBuffer("TransientBufA", bufDesc);
    auto bufB = rg.CreateBuffer("TransientBufB", bufDesc);

    ignite::RGTextureDesc texDesc;
    texDesc.width = 64;
    texDesc.height = 64;
    texDesc.format = nri::Format::RGBA8_UNORM;
    auto outTex = rg.CreateTexture("OutputTex", texDesc);
    auto deadTex = rg.CreateTexture("DeadTex", texDesc);

    std::vector<std::string> execOrder;

    rg.AddPass("ProducerCompute", ignite::RGPassType::Compute,
        [&](ignite::RGPassBuilder &b)
        {
            b.UseAsyncCompute();
            b.WriteBuffer(bufA, nri::AccessBits::SHADER_RESOURCE_STORAGE, nri::StageBits::COMPUTE_SHADER);
        },
        [&](nri::CommandBuffer *, const ignite::RGPassResources &)
        {
            execOrder.push_back("ProducerCompute");
        });

    rg.AddPass("DeadPass", ignite::RGPassType::Graphics,
        [&](ignite::RGPassBuilder &b)
        {
            b.WriteColor(deadTex);
        },
        [&](nri::CommandBuffer *, const ignite::RGPassResources &)
        {
            execOrder.push_back("DeadPass");
        });

    rg.AddPass("ConsumerPass", ignite::RGPassType::Graphics,
        [&](ignite::RGPassBuilder &b)
        {
            b.ReadBuffer(bufA, nri::AccessBits::SHADER_RESOURCE, nri::StageBits::FRAGMENT_SHADER);
            b.WriteBuffer(bufB, nri::AccessBits::SHADER_RESOURCE_STORAGE, nri::StageBits::FRAGMENT_SHADER);
            b.WriteColor(outTex);
        },
        [&](nri::CommandBuffer *, const ignite::RGPassResources &)
        {
            execOrder.push_back("ConsumerPass");
        });

    rg.MarkOutput(outTex);
    rg.Compile(&pool);

    const auto &stats = rg.GetStats();
    EXPECT_EQ(stats.totalPasses, 3u);
    EXPECT_EQ(stats.culledPasses, 1u);
    EXPECT_EQ(stats.asyncComputePasses, 1u);
    EXPECT_GE(stats.transientBuffers, 2u);

    rg.Execute(nullptr, nullptr);
    ASSERT_EQ(execOrder.size(), 2u);
    EXPECT_EQ(execOrder[0], "ProducerCompute");
    EXPECT_EQ(execOrder[1], "ConsumerPass");
}
