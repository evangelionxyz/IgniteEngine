// Copyright (c) 2026 Evangelion Manuhutu

#include <gtest/gtest.h>

#include "ignite/core/game_instance.hpp"
#include "ignite/core/save_game.hpp"
#include "ignite/physics/3d/physics_3d.hpp"
#include "ignite/project/project.hpp"
#include "ignite/scene/component.hpp"
#include "ignite/scene/entity.hpp"
#include "ignite/scene/scene.hpp"
#include "ignite/scene/scene_manager.hpp"
#include "ignite/world/world_asset.hpp"
#include "ignite/world/world_partition.hpp"

#include <nlohmann/json.hpp>
#include <filesystem>
#include <fstream>

namespace
{
    using namespace ignite;

    TEST(M5SaveGameTests, AtomicWriteBackupCompressionMigrationAndEntityRestore)
    {
        const std::filesystem::path tmpDir = std::filesystem::temp_directory_path() / "ignite_m5_save_test";
        std::error_code ec;
        std::filesystem::remove_all(tmpDir, ec);
        std::filesystem::create_directories(tmpDir, ec);

        auto &mgr = SaveGameManager::Get();
        mgr.SetSaveDirectory(tmpDir);
        mgr.ClearMigrations();

        auto &store = PersistentGameStore::Get();
        store.Clear();
        store.SetString("difficulty", "Nightmare");
        store.SetInt("shrines", 2);
        store.SetFloat("masterVol", 0.75);
        store.SetBool("bossDefeated", true);

        Ref<Scene> scene = CreateRef<Scene>();
        Entity hero = SceneManager::CreateEntity(scene.get(), "Hero", EntityType_Node);
        auto &tr = hero.GetComponent<TransformComponent>();
        tr.local.translation = glm::vec3(12.0f, 3.0f, -7.0f);
        auto &se = hero.AddComponent<SaveableEntityComponent>();
        se.saveKey = "hero_main";
        se.customStateJson = R"({"hp":82})";
        auto &gt = hero.AddComponent<GameplayTagComponent>();
        gt.AddTag("State.Blessed");
        auto &rc = hero.AddComponent<RenderingComponent>();
        rc.visible = false;

        // Save v1 compressed
        const std::vector<uint8_t> fakePng = { 0x89, 0x50, 0x4E, 0x47 };
        ASSERT_TRUE(mgr.SaveSlot("slot_1", "Courtyard Shrine", scene.get(), R"({"wave":3})", true, 1, fakePng));
        EXPECT_TRUE(mgr.SlotExists("slot_1"));

        // Second save should create .bak atomically
        tr.local.translation = glm::vec3(20.0f, 1.0f, 4.0f);
        ASSERT_TRUE(mgr.SaveSlot("slot_1", "Courtyard Shrine 2", scene.get(), R"({"wave":4})", true, 1, fakePng));
        EXPECT_TRUE(std::filesystem::exists(tmpDir / "slot_1.ixsave.bak"));

        // Mutate state & register chained migrations v1 -> v2 -> v3
        tr.local.translation = glm::vec3(0.0f);
        rc.visible = true;
        gt.ClearTags();
        se.customStateJson.clear();
        store.Clear();

        mgr.RegisterMigration(1, 2, [](std::string &payload) {
            auto j = nlohmann::json::parse(payload);
            j["custom"]["migratedV2"] = true;
            payload = j.dump();
            return true;
        });
        mgr.RegisterMigration(2, 3, [](std::string &payload) {
            auto j = nlohmann::json::parse(payload);
            j["custom"]["migratedV3"] = true;
            payload = j.dump();
            return true;
        });

        SaveSlotHeader hdr;
        std::string customOut;
        ASSERT_TRUE(mgr.LoadSlot("slot_1", hdr, customOut, scene.get(), 3));
        EXPECT_EQ(hdr.schemaVersion, 3u);
        EXPECT_EQ(hdr.slotLabel, "Courtyard Shrine 2");
        EXPECT_EQ(hdr.thumbnailPng, fakePng);

        const auto customJson = nlohmann::json::parse(customOut);
        EXPECT_EQ(customJson.value("wave", 0), 4);
        EXPECT_TRUE(customJson.value("migratedV2", false));
        EXPECT_TRUE(customJson.value("migratedV3", false));

        // Verify entity + PersistentGameStore restored
        EXPECT_NEAR(tr.local.translation.x, 20.0f, 1e-3f);
        EXPECT_FALSE(rc.visible);
        EXPECT_TRUE(gt.HasTag("State.Blessed"));
        EXPECT_EQ(se.customStateJson, R"({"hp":82})");
        EXPECT_EQ(store.GetString("difficulty"), "Nightmare");
        EXPECT_EQ(store.GetInt("shrines"), 2);
        EXPECT_NEAR(store.GetFloat("masterVol"), 0.75, 1e-4);
        EXPECT_TRUE(store.GetBool("bossDefeated"));

        // Corrupt primary and confirm .bak fallback works
        {
            std::ofstream corrupt(tmpDir / "slot_1.ixsave", std::ios::binary | std::ios::trunc);
            corrupt << "BADDATA";
        }
        SaveSlotHeader bakHdr;
        std::string bakCustom;
        EXPECT_TRUE(mgr.LoadSlot("slot_1", bakHdr, bakCustom, nullptr, 1));
        EXPECT_EQ(bakHdr.slotLabel, "Courtyard Shrine");

        EXPECT_EQ(mgr.ListSlots().size(), 0u); // corrupted primary skipped by ListSlots
        EXPECT_TRUE(mgr.DeleteSlot("slot_1"));
        EXPECT_FALSE(mgr.SlotExists("slot_1"));

        mgr.ClearMigrations();
        std::filesystem::remove_all(tmpDir, ec);
    }

    TEST(M5GameInstanceAndStoreTests, LifecycleHooksAndJsonRoundTrip)
    {
        auto &gi = GameInstanceRuntime::Get();
        gi.ResetCounters();
        int initCount = 0, beforeCount = 0, afterCount = 0, shutCount = 0;
        gi.RegisterLifecycleCallbacks(
            [&](const std::string &) { ++initCount; },
            [&](AssetHandle) { ++beforeCount; },
            [&](AssetHandle) { ++afterCount; },
            [&]() { ++shutCount; });

        gi.NotifyInit("ActionArena.ArenaGameInstance");
        EXPECT_TRUE(gi.IsInitialized());
        gi.NotifyBeforeSceneUnload(AssetHandle(101));
        gi.NotifyAfterSceneLoad(AssetHandle(101));
        EXPECT_EQ(gi.GetTransitionCount(), 1u);
        EXPECT_EQ(gi.GetCurrentSceneHandle(), AssetHandle(101));
        gi.NotifyShutdown();
        EXPECT_FALSE(gi.IsInitialized());

        EXPECT_EQ(initCount, 1);
        EXPECT_EQ(beforeCount, 1);
        EXPECT_EQ(afterCount, 1);
        EXPECT_EQ(shutCount, 1);
        gi.ClearLifecycleCallbacks();

        auto &store = PersistentGameStore::Get();
        store.Clear();
        store.SetString("k1", "hello");
        store.SetInt("k2", 42);
        const std::string snap = store.ToJson();
        store.Clear();
        EXPECT_FALSE(store.HasKey("k1"));
        EXPECT_TRUE(store.FromJson(snap));
        EXPECT_EQ(store.GetString("k1"), "hello");
        EXPECT_EQ(store.GetInt("k2"), 42);
    }

    TEST(M5AsyncTransitionAndWorldPartition3DTests, StreamingVolumeLoadsAndUnloads3DCellWithPhysics)
    {
        // Async transition state progression sanity
        SceneManager::CancelTransition();
        SceneManager::TransitionOptions opts;
        opts.loadingDocumentPath = "Assets/UI/LoadingOverlay.rml";
        opts.fadeOutSec = 0.2f;
        opts.fadeInSec = 0.2f;
        ASSERT_TRUE(SceneManager::LoadSceneAsync(AssetHandle(999999), opts));
        EXPECT_EQ(SceneManager::GetTransitionStatus().stage, SceneManager::TransitionStage::FadeOut);
        SceneManager::UpdateTransition(0.25f);
        EXPECT_EQ(SceneManager::GetTransitionStatus().stage, SceneManager::TransitionStage::LoadingAssets);
        SceneManager::CancelTransition();
        EXPECT_FALSE(SceneManager::IsTransitionActive());

        // WorldPartition 3D streaming + StreamingVolumeComponent trigger (needs Project for Jolt m_Physics3D)
        ProjectInfo pInfo;
        pInfo.name = "M5StreamTest";
        pInfo.rootDirectory = std::filesystem::temp_directory_path() / "ignite_m5_stream_proj";
        std::error_code pec;
        std::filesystem::create_directories(pInfo.rootDirectory, pec);
        pInfo.filepath = "M5StreamTest.ixproj";
        pInfo.physics3DType = physics::Physics3DType::Jolt;
        Ref<Project> proj = CreateRef<Project>(pInfo);
        Project::SetActive(proj);

        Ref<Scene> mainScene = CreateRef<Scene>(proj.get());
        mainScene->OnStart(ESceneState::Play);

        Ref<Scene> cellScene = CreateRef<Scene>();
        Entity boxEnt = SceneManager::CreateEntity(cellScene.get(), "StreamedPillar", EntityType_Node);
        auto &btr = boxEnt.GetComponent<TransformComponent>();
        btr.local.translation = glm::vec3(50.0f, 1.0f, 0.0f);
        boxEnt.AddComponent<BoxColliderComponent>();
        boxEnt.AddComponent<RigidbodyComponent>().bodyType = physics::BodyType::Static;

        Ref<WorldAsset> world = CreateRef<WorldAsset>();
        WorldCellDescriptor cellDesc;
        cellDesc.id = ignite::UUID(7777ULL);
        cellDesc.coordinateXZ = glm::ivec2(5, 0);
        cellDesc.payloadHandle = AssetHandle(8888ULL);
        world->cellSize = glm::vec2(10.0f, 10.0f);
        world->cells.push_back(cellDesc);

        Ref<WorldPartition> wp = CreateRef<WorldPartition>();
        WorldPartitionConfig cfg;
        cfg.loadingRadius = 5.0f;
        cfg.unloadingRadius = 10.0f;
        wp->Initialize(world, mainScene, nullptr, cfg);
        wp->RegisterTestCellScene(AssetHandle(8888ULL), cellScene);
        mainScene->SetWorldPartition(wp);

        Entity volEnt = SceneManager::CreateEntity(mainScene.get(), "HallVolume", EntityType_Node);
        volEnt.GetComponent<TransformComponent>().world.translation = glm::vec3(20.0f, 0.0f, 0.0f);
        auto &sv = volEnt.AddComponent<StreamingVolumeComponent>();
        sv.targetCellId = ignite::UUID(7777ULL);
        sv.triggerRadius = 6.0f;
        sv.loadOnEnter = true;
        sv.unloadOnExit = true;

        // Far away -> unloaded
        wp->Update(glm::vec3(0.0f));
        EXPECT_FALSE(mainScene->IsCellMounted(ignite::UUID(7777ULL)));

        // Enter StreamingVolume -> force-loaded & mounted with live Jolt 3D static actor
        wp->Update(glm::vec3(20.0f, 0.0f, 0.0f));
        EXPECT_TRUE(mainScene->IsCellMounted(ignite::UUID(7777ULL)));
        Entity mounted = SceneManager::GetEntity(mainScene.get(), "StreamedPillar");
        ASSERT_TRUE(mounted.IsValid());
        EXPECT_FALSE(mounted.GetComponent<RigidbodyComponent>().staticActor.expired());

        // Exit StreamingVolume -> unloaded cleanly
        wp->Update(glm::vec3(0.0f));
        EXPECT_FALSE(mainScene->IsCellMounted(ignite::UUID(7777ULL)));

        wp->Shutdown();
        mainScene->OnStop();
        mainScene.reset();
        cellScene.reset();
        Project::CloseActive();
        proj.reset();
        std::filesystem::remove_all(pInfo.rootDirectory, pec);
    }
}
