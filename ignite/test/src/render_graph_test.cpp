// Copyright (c) 2026 Evangelion Manuhutu

#include <gtest/gtest.h>

#include "ignite/graphics/render_graph.hpp"
#include "ignite/graphics/texture.hpp"

#include <vector>
#include <string>

namespace
{
    Ref<ignite::Texture> CreateHeadlessTestTexture(const std::string &name, nri::Format fmt = nri::Format::RGBA8_UNORM)
    {
        ignite::TextureCreateInfo ci = {};
        ci.width = 128;
        ci.height = 128;
        ci.depth = 1;
        ci.mipLevels = 1;
        ci.arraySize = 1;
        ci.sampleCount = 1;
        ci.format = fmt;
        ci.isRenderTarget = true;
        ci.deferGpuCreate = true;
        ci.initialLayout = nri::Layout::UNDEFINED;
        ci.initialAccess = nri::AccessBits::NONE;
        ci.initialStages = nri::StageBits::NONE;
        ci.keepInitialState = true;

        auto tex = ignite::Texture::Create(ci, name);
        if (tex)
        {
            tex->SetCurrentState(nri::Layout::UNDEFINED, nri::AccessBits::NONE, nri::StageBits::NONE);
        }
        return tex;
    }
}

TEST(RenderGraphTest, DeadPassCulling)
{
    ignite::RenderGraph rg;
    ignite::RenderGraphResourcePool pool;

    ignite::RGTextureDesc desc;
    desc.width = 256;
    desc.height = 256;
    desc.format = nri::Format::RGBA8_UNORM;

    auto tDead1 = rg.CreateTexture("Dead1", desc);
    auto tDead2 = rg.CreateTexture("Dead2", desc);
    auto tLiveA = rg.CreateTexture("LiveA", desc);
    auto tLiveOut = rg.CreateTexture("LiveOut", desc);

    std::vector<std::string> executedOrder;

    const uint32_t passDead1 = rg.AddPass("PassDead1", ignite::RGPassType::Graphics,
        [&](ignite::RGPassBuilder &b) { b.WriteColor(tDead1); },
        [&](nri::CommandBuffer *, const ignite::RGPassResources &) { executedOrder.push_back("PassDead1"); });

    const uint32_t passDead2 = rg.AddPass("PassDead2", ignite::RGPassType::Graphics,
        [&](ignite::RGPassBuilder &b) { b.ReadTexture(tDead1); b.WriteColor(tDead2); },
        [&](nri::CommandBuffer *, const ignite::RGPassResources &) { executedOrder.push_back("PassDead2"); });

    const uint32_t passA = rg.AddPass("PassA", ignite::RGPassType::Graphics,
        [&](ignite::RGPassBuilder &b) { b.WriteColor(tLiveA); },
        [&](nri::CommandBuffer *, const ignite::RGPassResources &) { executedOrder.push_back("PassA"); });

    const uint32_t passB = rg.AddPass("PassB", ignite::RGPassType::Graphics,
        [&](ignite::RGPassBuilder &b) { b.ReadTexture(tLiveA); b.WriteColor(tLiveOut); },
        [&](nri::CommandBuffer *, const ignite::RGPassResources &) { executedOrder.push_back("PassB"); });

    const uint32_t passSideEffect = rg.AddPass("PassSideEffect", ignite::RGPassType::Compute,
        [&](ignite::RGPassBuilder &b) { b.HasSideEffects(); },
        [&](nri::CommandBuffer *, const ignite::RGPassResources &) { executedOrder.push_back("PassSideEffect"); });

    rg.MarkOutput(tLiveOut);
    rg.Compile(&pool);

    EXPECT_TRUE(rg.IsPassCulled(passDead1));
    EXPECT_TRUE(rg.IsPassCulled(passDead2));
    EXPECT_FALSE(rg.IsPassCulled(passA));
    EXPECT_FALSE(rg.IsPassCulled(passB));
    EXPECT_FALSE(rg.IsPassCulled(passSideEffect));

    const auto &stats = rg.GetStats();
    EXPECT_EQ(stats.totalPasses, 5u);
    EXPECT_EQ(stats.culledPasses, 2u);
    EXPECT_EQ(stats.executedPasses, 3u);

    rg.Execute(nullptr, nullptr);
    ASSERT_EQ(executedOrder.size(), 3u);
    EXPECT_EQ(executedOrder[0], "PassA");
    EXPECT_EQ(executedOrder[1], "PassB");
    EXPECT_EQ(executedOrder[2], "PassSideEffect");
}

TEST(RenderGraphTest, TransientTexturePoolingAndAliasing)
{
    ignite::RenderGraph rg;
    ignite::RenderGraphResourcePool pool;

    ignite::RGTextureDesc desc;
    desc.width = 512;
    desc.height = 512;
    desc.format = nri::Format::RGBA16_SFLOAT;

    // Frame 1: tEarly lifetime [0, 1], tOverlap lifetime [1, 2], tLate lifetime [2, 3].
    // tEarly and tLate do not overlap (tEarly's lastPass=1 < tLate's firstPass=2),
    // wait: at pass 1 tEarly is released right after pass 1's firstPass allocations, so pass 2 acquires the aliased tEarly!
    auto tEarly = rg.CreateTexture("TransientEarly", desc);
    auto tOverlap = rg.CreateTexture("TransientOverlap", desc);
    auto tLate = rg.CreateTexture("TransientLate", desc);
    auto tFinal = rg.CreateTexture("TransientFinal", desc);

    ignite::Texture *earlyPtr = nullptr;
    ignite::Texture *overlapPtr = nullptr;
    ignite::Texture *latePtr = nullptr;

    rg.AddPass("P0", ignite::RGPassType::Graphics,
        [&](ignite::RGPassBuilder &b) { b.WriteColor(tEarly); },
        [&](nri::CommandBuffer *, const ignite::RGPassResources &res)
        {
            earlyPtr = res.GetTexture(tEarly).get();
        });

    rg.AddPass("P1", ignite::RGPassType::Graphics,
        [&](ignite::RGPassBuilder &b)
        {
            b.ReadTexture(tEarly);
            b.WriteColor(tOverlap);
        },
        [&](nri::CommandBuffer *, const ignite::RGPassResources &res)
        {
            overlapPtr = res.GetTexture(tOverlap).get();
        });

    rg.AddPass("P2", ignite::RGPassType::Graphics,
        [&](ignite::RGPassBuilder &b)
        {
            b.ReadTexture(tOverlap);
            b.WriteColor(tLate);
        },
        [&](nri::CommandBuffer *, const ignite::RGPassResources &res)
        {
            latePtr = res.GetTexture(tLate).get();
        });

    rg.AddPass("P3", ignite::RGPassType::Graphics,
        [&](ignite::RGPassBuilder &b)
        {
            b.ReadTexture(tLate);
            b.WriteColor(tFinal);
        },
        nullptr);

    rg.MarkOutput(tFinal);
    rg.Compile(&pool);
    rg.Execute(nullptr, nullptr);

    ASSERT_NE(earlyPtr, nullptr);
    ASSERT_NE(overlapPtr, nullptr);
    ASSERT_NE(latePtr, nullptr);
    EXPECT_NE(earlyPtr, overlapPtr);
    EXPECT_EQ(earlyPtr, latePtr);
    EXPECT_GE(rg.GetStats().aliasedTransientReuses, 1u);

    const uint32_t poolCountAfterFrame1 = pool.GetPooledTextureCount();
    EXPECT_GE(poolCountAfterFrame1, 2u);

    // Frame 2: Reusing pool should not allocate additional physical textures
    pool.BeginFrame();
    rg.Reset();

    auto t2A = rg.CreateTexture("Frame2A", desc);
    auto t2B = rg.CreateTexture("Frame2B", desc);
    rg.AddPass("F2P0", ignite::RGPassType::Graphics,
        [&](ignite::RGPassBuilder &b) { b.WriteColor(t2A); },
        nullptr);
    rg.AddPass("F2P1", ignite::RGPassType::Graphics,
        [&](ignite::RGPassBuilder &b) { b.ReadTexture(t2A); b.WriteColor(t2B); },
        nullptr);
    rg.MarkOutput(t2B);
    rg.Compile(&pool);
    rg.Execute(nullptr, nullptr);

    EXPECT_EQ(pool.GetPooledTextureCount(), poolCountAfterFrame1);
    EXPECT_GE(rg.GetStats().pooledTransientAllocations, 1u);
}

TEST(RenderGraphTest, StateTrackingTransitions)
{
    ignite::RenderGraph rg;

    Ref<ignite::Texture> srcTex = CreateHeadlessTestTexture("StateSrc", nri::Format::RGBA8_UNORM);
    Ref<ignite::Texture> dstTex = CreateHeadlessTestTexture("StateDst", nri::Format::RGBA8_UNORM);
    ASSERT_NE(srcTex, nullptr);
    ASSERT_NE(dstTex, nullptr);
    EXPECT_EQ(srcTex->GetCurrentLayout(), nri::Layout::UNDEFINED);

    auto hSrc = rg.ImportTexture("Src", srcTex);
    auto hDst = rg.ImportTexture("Dst", dstTex);

    nri::Layout layoutDuringRender = nri::Layout::UNDEFINED;
    nri::Layout layoutDuringRead = nri::Layout::UNDEFINED;

    rg.AddPass("RenderPass", ignite::RGPassType::Graphics,
        [&](ignite::RGPassBuilder &b) { b.WriteColor(hSrc); },
        [&](nri::CommandBuffer *, const ignite::RGPassResources &res)
        {
            layoutDuringRender = res.GetTexture(hSrc)->GetCurrentLayout();
        });

    rg.AddPass("ReadPass", ignite::RGPassType::Compute,
        [&](ignite::RGPassBuilder &b)
        {
            b.ReadTexture(hSrc, nri::StageBits::COMPUTE_SHADER);
            b.WriteStorageTexture(hDst, nri::StageBits::COMPUTE_SHADER);
        },
        [&](nri::CommandBuffer *, const ignite::RGPassResources &res)
        {
            layoutDuringRead = res.GetTexture(hSrc)->GetCurrentLayout();
        });

    rg.AddPass("CopyPass", ignite::RGPassType::Transfer,
        [&](ignite::RGPassBuilder &b)
        {
            b.CopySource(hDst);
            b.CopyDest(hSrc);
        },
        nullptr);

    rg.MarkOutput(hSrc);
    rg.Compile(nullptr);
    rg.Execute(nullptr, nullptr);

    EXPECT_EQ(layoutDuringRender, nri::Layout::COLOR_ATTACHMENT);
    EXPECT_EQ(layoutDuringRead, nri::Layout::SHADER_RESOURCE);
    EXPECT_EQ(dstTex->GetCurrentLayout(), nri::Layout::COPY_SOURCE);
    EXPECT_EQ(srcTex->GetCurrentLayout(), nri::Layout::COPY_DESTINATION);
    EXPECT_GE(rg.GetStats().barriersEmitted, 4u);
}
