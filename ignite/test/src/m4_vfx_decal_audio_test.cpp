// Copyright (c) 2026 Evangelion Manuhutu

#include <gtest/gtest.h>

#include "ignite/audio/audio_mixer.hpp"
#include "ignite/audio/fmod_audio.hpp"
#include "ignite/audio/fmod_dsp.hpp"
#include "ignite/audio/surface_audio_table.hpp"
#include "ignite/graphics/renderer/decal_pool.hpp"
#include "ignite/graphics/renderer/decal_system.hpp"
#include "ignite/graphics/vfx/effekseer_system.hpp"
#include "ignite/graphics/vfx/trail_renderer.hpp"
#include "ignite/graphics/vfx/vfx_effect.hpp"
#include "ignite/scene/component.hpp"
#include "ignite/scene/entity.hpp"
#include "ignite/scene/scene.hpp"

#include <filesystem>

namespace
{
    using namespace ignite;

    TEST(M4EffekseerRuntimeTests, LoadsAndStepsRealSampleEffectCpuOnly)
    {
        auto &efk = EffekseerSystem::Get();
        ASSERT_TRUE(efk.InitCpuOnly(2048));

        std::filesystem::path fxPath = std::filesystem::path("projects/ActionArena/Assets/VFX/Laser01.efk");
        if (!std::filesystem::exists(fxPath))
            fxPath = std::filesystem::path("../../projects/ActionArena/Assets/VFX/Laser01.efk");
        if (!std::filesystem::exists(fxPath))
            GTEST_SKIP() << "Sample Laser01.efk not present from current working directory";

        auto asset = VfxEffect::CreateFromFile(fxPath);
        ASSERT_NE(asset, nullptr);
        EXPECT_EQ(asset->GetAssetType(), AssetType::VfxEffect);
        EXPECT_GT(asset->GetRawBytes().size(), 0u);

        const int32_t handle = efk.Play(fxPath, glm::vec3(1.0f, 2.0f, 3.0f), glm::vec3(0.0f), 1.5f, 1.0f);
        ASSERT_GE(handle, 0);
        EXPECT_TRUE(efk.Exists(handle));

        efk.SetSpeed(handle, 1.25f);
        efk.SetDynamicInput(handle, 0, 0.75f);
        efk.Update(1.0f / 60.0f);
        EXPECT_GE(efk.GetActiveInstanceCount(), 0);

        efk.Stop(handle);
        efk.Update(1.0f / 60.0f);
        EXPECT_FALSE(efk.Exists(handle));
        efk.Shutdown();
    }

    TEST(M4TrailRendererTests, BuildsRibbonGeometryRespectsMinDistAndExpires)
    {
        auto &tr = TrailRenderer::Get();
        tr.ClearAll();

        const ignite::UUID id(424242ULL);
        TrailRendererComponent comp;
        comp.emitting = true;
        comp.lifetime = 0.5f;
        comp.minVertexDistance = 0.25f;
        comp.startWidth = 0.4f;
        comp.endWidth = 0.0f;

        tr.UpdateEntityTrail(id, glm::vec3(0.0f, 0.0f, 0.0f), glm::vec3(0.0f, 1.0f, 0.0f), comp, 0.016f);
        tr.UpdateEntityTrail(id, glm::vec3(0.05f, 0.0f, 0.0f), glm::vec3(0.0f, 1.0f, 0.0f), comp, 0.016f); // below minDist
        ASSERT_NE(tr.GetTrailPoints(id), nullptr);
        EXPECT_EQ(tr.GetTrailPoints(id)->size(), 1u);

        tr.UpdateEntityTrail(id, glm::vec3(1.0f, 0.0f, 0.0f), glm::vec3(0.0f, 1.0f, 0.0f), comp, 0.016f);
        tr.UpdateEntityTrail(id, glm::vec3(2.0f, 0.0f, 0.0f), glm::vec3(0.0f, 1.0f, 0.0f), comp, 0.016f);
        ASSERT_EQ(tr.GetTrailPoints(id)->size(), 3u);

        std::vector<TrailVertex> verts;
        std::vector<uint32_t> indices;
        TrailRenderer::BuildRibbonGeometry(*tr.GetTrailPoints(id), glm::vec3(1.0f, 2.0f, 5.0f), comp, verts, indices);
        EXPECT_EQ(verts.size(), 6u);
        EXPECT_EQ(indices.size(), 12u);

        // Expire all points
        comp.emitting = false;
        tr.UpdateEntityTrail(id, glm::vec3(2.0f, 0.0f, 0.0f), glm::vec3(0.0f, 1.0f, 0.0f), comp, 1.0f);
        EXPECT_EQ(tr.GetTrailPoints(id), nullptr);
        tr.ClearAll();
    }

    TEST(M4DecalPoolTests, RingEvictionFadeOutAndUvProjection)
    {
        Ref<Scene> scene = CreateRef<Scene>();
        auto &pool = DecalPool::Get();
        pool.Clear(scene.get());
        pool.SetMaxDecals(3);

        for (int i = 0; i < 5; ++i)
        {
            pool.SpawnDecal(scene.get(), glm::vec3(static_cast<float>(i), 0.0f, 0.0f),
                glm::vec3(0.0f, 1.0f, 0.0f), glm::vec3(2.0f), AssetHandle(0), glm::vec4(1.0f), 2.0f, 1.0f);
        }
        EXPECT_EQ(pool.GetActiveCount(), 3u);

        // Advance halfway into fade-out window (age = 1.5s, lifetime = 2.0s, fadeOut = 1.0s => opacity ~ 0.5)
        pool.Update(scene.get(), 1.5f);
        auto gathered = DecalSystem::GatherDecals(scene.get());
        ASSERT_EQ(gathered.size(), 3u);
        EXPECT_NEAR(gathered[0].params.x, 0.5f, 1e-3f);

        // Project world point at decal center -> UV (0.5, 0.5)
        glm::vec2 uv(0.0f);
        const glm::vec3 centerPos(gathered[0].worldMatrix[3]);
        EXPECT_TRUE(DecalSystem::ProjectPointToDecalUV(gathered[0], centerPos, uv));
        EXPECT_NEAR(uv.x, 0.5f, 1e-3f);
        EXPECT_NEAR(uv.y, 0.5f, 1e-3f);

        // Advance past lifetime -> evicted
        pool.Update(scene.get(), 1.0f);
        EXPECT_EQ(pool.GetActiveCount(), 0u);
        pool.SetMaxDecals(64);
    }

    TEST(M4AudioMixerAndDspTests, SnapshotsLowPassSerializationAndSurfaceTable)
    {
        auto &mixer = AudioMixer::Get();
        mixer.InitDefaultBuses();

        EXPECT_TRUE(mixer.TransitionToSnapshot("Normal", 0.0f));
        EXPECT_NEAR(mixer.GetBusVolume("SFX"), 1.0f, 1e-3f);
        EXPECT_NEAR(mixer.GetBusLowPass("SFX"), 22000.0f, 1.0f);

        EXPECT_TRUE(mixer.TransitionToSnapshot("Paused", 0.5f));
        mixer.Update(0.25f);
        EXPECT_LT(mixer.GetBusVolume("SFX"), 1.0f);
        EXPECT_GT(mixer.GetBusVolume("SFX"), 0.15f);
        EXPECT_LT(mixer.GetBusLowPass("SFX"), 22000.0f);
        mixer.Update(0.3f);
        EXPECT_NEAR(mixer.GetBusVolume("SFX"), 0.15f, 1e-2f);
        EXPECT_NEAR(mixer.GetBusLowPass("SFX"), 900.0f, 1.0f);

        const std::filesystem::path tmpDir = std::filesystem::temp_directory_path() / "ignite_m4_audio_test";
        std::filesystem::create_directories(tmpDir);
        const std::filesystem::path mixFile = tmpDir / "test.ixmixer";
        EXPECT_TRUE(mixer.SaveToFile(mixFile));
        EXPECT_TRUE(mixer.LoadFromFile(mixFile));

        // SurfaceAudioTable round-trip
        SurfaceAudioTable table;
        table.SetEntry("Default", { "def.ixcue", 0.8f, 0.95f, 1.05f });
        table.SetEntry("Metal", { "metal.ixcue", 1.0f, 0.9f, 1.1f });
        const std::filesystem::path surfFile = tmpDir / "test.ixsurface";
        EXPECT_TRUE(table.Serialize(surfFile));

        auto loaded = SurfaceAudioTable::CreateFromFile(surfFile);
        ASSERT_NE(loaded, nullptr);
        ASSERT_NE(loaded->Resolve("Metal"), nullptr);
        EXPECT_EQ(loaded->Resolve("Metal")->cuePath, "metal.ixcue");
        ASSERT_NE(loaded->Resolve("UnknownMaterial"), nullptr);
        EXPECT_EQ(loaded->Resolve("UnknownMaterial")->cuePath, "def.ixcue");

        // Verify FMOD DSP wrappers if FMOD system initialized
        if (FmodAudio::GetFmodSystem())
        {
            auto rev = FmodReverb::Create();
            ASSERT_NE(rev->GetFmodDsp(), nullptr);
            rev->SetLowShelfGain(-4.5f);
            EXPECT_NEAR(rev->GetLowShelfGain(), -4.5f, 0.1f);
            rev->SetHighCut(4200.0f);
            EXPECT_NEAR(rev->GetHighCut(), 4200.0f, 1.0f);
            rev->SetDryLevel(-2.0f);
            EXPECT_NEAR(rev->GetDryLevel(), -2.0f, 0.1f);
            rev->Release();

            auto delay = FmodDelay::Create();
            EXPECT_NE(delay->GetFmodDsp(), nullptr);
            delay->Release();

            auto lp = FmodLowPass::Create();
            ASSERT_NE(lp->GetFmodDsp(), nullptr);
            lp->SetCutoff(1200.0f);
            EXPECT_NEAR(lp->GetCutoff(), 1200.0f, 5.0f);
            lp->Release();
        }

        std::error_code ec;
        std::filesystem::remove_all(tmpDir, ec);
    }
}
