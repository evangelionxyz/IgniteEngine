// Copyright (c) 2026 Evangelion Manuhutu

#include <gtest/gtest.h>

#include "ignite/scene/scene.hpp"
#include "ignite/scene/scene_manager.hpp"
#include "ignite/scene/entity.hpp"
#include "ignite/scene/component.hpp"
#include "ignite/scene/camera_manager.hpp"
#include "ignite/serializer/entity_serializer.hpp"
#include "ignite/serializer/serializer.hpp"
#include "ignite/core/vfs/vfs.hpp"
#include "ignite/project/project.hpp"

#include <cmath>
#include <filesystem>
#include <string>

namespace
{
    using namespace ignite;

    Ref<Project> CreateM2TestProject(const std::string &name)
    {
        const std::filesystem::path root = vfs::GetExecutableDirectory() / "test-resources" / "temp" / name;
        if (std::filesystem::exists(root))
            std::filesystem::remove_all(root);
        std::filesystem::create_directories(root);

        ProjectInfo info;
        info.name = name;
        info.filepath = root / (name + ".ixproj");
        info.rootDirectory = root;
        info.assetDirectory = "Assets";
        info.scriptsDirectory = "Scripts";
        info.assetRegistryFilepath = "AssetRegistry.ixreg";
        info.configuration = ProjectConfiguration::Release;
        return Project::Create(info);
    }

    class M2CameraManagerTests : public ::testing::Test
    {
    protected:
        Ref<Project> m_Project;
        Ref<Scene> m_Scene;

        void SetUp() override
        {
            m_Project = CreateM2TestProject("M2CamTest");
            m_Scene = CreateRef<Scene>(m_Project.get());
        }

        void TearDown() override
        {
            m_Scene.reset();
            m_Project.reset();
            Project::CloseActive();
        }
    };

    TEST_F(M2CameraManagerTests, PrioritySelectionAndBlendCurveInterpolation)
    {
        Entity mainCam = SceneManager::CreateEmptyEntity(m_Scene.get(), "MainCam");
        auto &cc = mainCam.AddComponent<CameraComponent>();
        cc.primary = true;

        Entity lowCam = SceneManager::CreateEmptyEntity(m_Scene.get(), "LowVCam");
        auto &lvc = lowCam.AddComponent<VirtualCameraComponent>();
        lvc.priority = 1;
        lvc.active = true;
        lvc.mode = VirtualCameraMode::FixedCutscene;
        lvc.fov = 60.0f;
        lvc.blendDuration = 0.0f;
        lowCam.GetTransform().world.translation = glm::vec3(0.0f, 2.0f, 5.0f);

        Entity highCam = SceneManager::CreateEmptyEntity(m_Scene.get(), "HighVCam");
        auto &hvc = highCam.AddComponent<VirtualCameraComponent>();
        hvc.priority = 10;
        hvc.active = false;
        hvc.mode = VirtualCameraMode::FixedCutscene;
        hvc.fov = 45.0f;
        hvc.blendDuration = 0.4f;
        hvc.blendCurve = CameraBlendCurve::EaseInOut;
        highCam.GetTransform().world.translation = glm::vec3(10.0f, 4.0f, 5.0f);

        CameraManager &cm = m_Scene->GetCameraManager();
        cm.Update(*m_Scene, 0.016f);
        EXPECT_EQ(cm.GetActiveVirtualCamera(), lowCam.GetUUID());
        EXPECT_NEAR(cc.camera.position.x, 0.0f, 0.01f);
        EXPECT_NEAR(cc.camera.fov, 60.0f, 0.1f);

        // Activate higher priority camera and blend halfway
        hvc.active = true;
        cm.Update(*m_Scene, 0.2f);
        EXPECT_EQ(cm.GetActiveVirtualCamera(), highCam.GetUUID());
        EXPECT_GT(cc.camera.position.x, 1.0f);
        EXPECT_LT(cc.camera.position.x, 9.0f);
        EXPECT_LT(cc.camera.fov, 59.0f);
        EXPECT_GT(cc.camera.fov, 46.0f);

        // Finish blend (rawDt capped at 0.1s per update)
        cm.Update(*m_Scene, 0.1f);
        cm.Update(*m_Scene, 0.1f);
        cm.Update(*m_Scene, 0.1f);
        EXPECT_NEAR(cc.camera.position.x, 10.0f, 0.05f);
        EXPECT_NEAR(cc.camera.fov, 45.0f, 0.1f);
    }

    TEST_F(M2CameraManagerTests, TraumaShakeAndImpulseSettleToZero)
    {
        Entity mainCam = SceneManager::CreateEmptyEntity(m_Scene.get(), "MainCam");
        auto &cc = mainCam.AddComponent<CameraComponent>();
        cc.primary = true;

        Entity vcam = SceneManager::CreateEmptyEntity(m_Scene.get(), "VCam");
        auto &vc = vcam.AddComponent<VirtualCameraComponent>();
        vc.mode = VirtualCameraMode::FixedCutscene;
        vcam.GetTransform().world.translation = glm::vec3(0.0f, 1.0f, 4.0f);

        CameraManager &cm = m_Scene->GetCameraManager();
        cm.Update(*m_Scene, 0.016f);
        const glm::vec3 restPos = cc.camera.position;

        cm.AddTrauma(0.8f, 2.0f);
        cm.AddImpulse(glm::vec3(1.0f, 0.0f, 0.0f), 4.0f);
        cm.Update(*m_Scene, 0.05f);
        EXPECT_GT(glm::length(cc.camera.position - restPos), 0.01f);

        // Advance enough unscaled time for trauma decay and critically-damped impulse to settle
        for (int i = 0; i < 40; ++i)
            cm.Update(*m_Scene, 0.05f);

        EXPECT_NEAR(cc.camera.position.x, restPos.x, 0.01f);
        EXPECT_NEAR(cc.camera.position.y, restPos.y, 0.01f);
        EXPECT_NEAR(cc.camera.position.z, restPos.z, 0.01f);
    }

    TEST_F(M2CameraManagerTests, SpringArmProximityDitherReducesFollowOpacity)
    {
        Entity mainCam = SceneManager::CreateEmptyEntity(m_Scene.get(), "MainCam");
        mainCam.AddComponent<CameraComponent>().primary = true;

        Entity player = SceneManager::CreateEmptyEntity(m_Scene.get(), "Player");
        auto &rc = player.AddComponent<RenderingComponent>();
        rc.cameraDitherOpacity = 1.0f;

        Entity vcam = SceneManager::CreateEmptyEntity(m_Scene.get(), "OrbitCam");
        auto &vc = vcam.AddComponent<VirtualCameraComponent>();
        vc.mode = VirtualCameraMode::ThirdPersonOrbit;
        vc.followTargetUUID = player.GetUUID();
        auto &arm = vcam.AddComponent<SpringArmComponent>();
        arm.targetArmLength = 0.6f;
        arm.currentArmLength = 0.6f;
        arm.minDitherDistance = 1.5f;

        m_Scene->GetCameraManager().Update(*m_Scene, 0.016f);
        EXPECT_LT(rc.cameraDitherOpacity, 0.99f);
        EXPECT_GE(rc.cameraDitherOpacity, 0.15f);
    }

    TEST(M2HitStopAndTimeDilationTests, HitStopFreezesCombatGroupsOnlyAndDecaysWithRawDt)
    {
        Ref<Project> project = CreateM2TestProject("M2HitStopTest");
        Ref<Scene> scene = CreateRef<Scene>(project.get());

        Entity player = SceneManager::CreateEmptyEntity(scene.get(), "Player");
        auto &ptd = player.AddComponent<TimeDilationComponent>();
        ptd.group = TimeGroup::Player;
        ptd.localTimeScale = 1.0f;

        Entity uiEnt = SceneManager::CreateEmptyEntity(scene.get(), "HUD");
        auto &utd = uiEnt.AddComponent<TimeDilationComponent>();
        utd.group = TimeGroup::UI;
        utd.localTimeScale = 1.0f;

        Entity slowEnemy = SceneManager::CreateEmptyEntity(scene.get(), "SlowEnemy");
        auto &etd = slowEnemy.AddComponent<TimeDilationComponent>();
        etd.group = TimeGroup::Enemy;
        etd.localTimeScale = 0.5f;

        EXPECT_NEAR(scene->GetEffectiveEntityDeltaTime(slowEnemy, 0.02f), 0.01f, 1e-5f);

        scene->TriggerHitStop(0.08f, 0.0f, kAllCombatTimeMask);
        EXPECT_TRUE(scene->IsHitStopActive());
        EXPECT_NEAR(scene->GetEffectiveEntityDeltaTime(player, 0.016f), 0.0f, 1e-6f);
        EXPECT_NEAR(scene->GetEffectiveEntityDeltaTime(slowEnemy, 0.016f), 0.0f, 1e-6f);
        EXPECT_NEAR(scene->GetEffectiveEntityDeltaTime(uiEnt, 0.016f), 0.016f, 1e-5f);

        // Camera & UI remain at full scale during combat hit-stop
        EXPECT_NEAR(scene->GetTimeGroupScale(TimeGroup::Camera), 1.0f, 1e-5f);
        EXPECT_NEAR(scene->GetTimeGroupScale(TimeGroup::Default), 0.0f, 1e-5f);

        // Entity-filtered hit-stop only freezes targeted entity
        scene->TriggerHitStop(0.08f, 0.0f, kAllCombatTimeMask, { player.GetUUID() });
        EXPECT_NEAR(scene->GetEffectiveEntityDeltaTime(player, 0.016f), 0.0f, 1e-6f);
        EXPECT_NEAR(scene->GetEffectiveEntityDeltaTime(slowEnemy, 0.016f), 0.008f, 1e-5f);

        scene.reset();
        project.reset();
        Project::CloseActive();
    }

    TEST(M2GameplayTagTests, HierarchicalMatchingAndSerializationRoundTrip)
    {
        GameplayTagComponent tags;
        tags.AddTag("State.Combat.Attacking");
        tags.AddTag("Faction.Player");

        EXPECT_TRUE(tags.HasTag("State"));
        EXPECT_TRUE(tags.HasTag("State.Combat"));
        EXPECT_TRUE(tags.HasTag("State.Combat.Attacking"));
        EXPECT_FALSE(tags.HasTag("State.Comb"));
        EXPECT_TRUE(tags.HasAny({ "Faction.Enemy", "Faction.Player" }));
        EXPECT_TRUE(tags.HasAll({ "State.Combat", "Faction" }));

        tags.RemoveTag("Faction.Player");
        EXPECT_FALSE(tags.HasTag("Faction"));

        // Verify JSON serialization round-trip for GameplayTag + VirtualCamera + SpringArm + TimeDilation
        Ref<Project> project = CreateM2TestProject("M2SerTest");
        Ref<Scene> scene = CreateRef<Scene>(project.get());

        Entity cam = SceneManager::CreateEmptyEntity(scene.get(), "RigCam");
        auto &vc = cam.AddComponent<VirtualCameraComponent>();
        vc.priority = 7;
        vc.fov = 52.0f;
        vc.mode = VirtualCameraMode::LockOn;
        auto &arm = cam.AddComponent<SpringArmComponent>();
        arm.targetArmLength = 5.5f;
        arm.minDitherDistance = 1.4f;
        auto &td = cam.AddComponent<TimeDilationComponent>();
        td.localTimeScale = 0.75f;
        td.group = TimeGroup::Camera;
        auto &gt = cam.AddComponent<GameplayTagComponent>();
        gt.AddTag("Camera.Combat.LockOn");

        const std::filesystem::path file = project->GetDirectory() / "m2_cam.ixscene";
        {
            Serializer sr(file);
            EntitySerializer::SerializeEntity(sr, cam);
            sr.Serialize();
        }

        JsonNode root = Serializer::Deserialize(file);
        Ref<Scene> loaded = CreateRef<Scene>(project.get());
        EntitySerializer::DeserializeEntity(root, loaded.get(), project.get());
        Entity loadedCam = SceneManager::GetEntity(loaded.get(), "RigCam");
        ASSERT_TRUE(loadedCam.IsValid());
        EXPECT_EQ(loadedCam.GetComponent<VirtualCameraComponent>().priority, 7);
        EXPECT_NEAR(loadedCam.GetComponent<VirtualCameraComponent>().fov, 52.0f, 0.01f);
        EXPECT_EQ(loadedCam.GetComponent<VirtualCameraComponent>().mode, VirtualCameraMode::LockOn);
        EXPECT_NEAR(loadedCam.GetComponent<SpringArmComponent>().targetArmLength, 5.5f, 0.01f);
        EXPECT_NEAR(loadedCam.GetComponent<TimeDilationComponent>().localTimeScale, 0.75f, 0.01f);
        EXPECT_EQ(loadedCam.GetComponent<TimeDilationComponent>().group, TimeGroup::Camera);
        EXPECT_TRUE(loadedCam.GetComponent<GameplayTagComponent>().HasTag("Camera.Combat"));

        loaded.reset();
        scene.reset();
        project.reset();
        Project::CloseActive();
    }
}
