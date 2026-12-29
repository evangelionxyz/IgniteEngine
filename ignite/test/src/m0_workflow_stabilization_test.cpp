// Copyright (c) 2026 Evangelion Manuhutu

#include <gtest/gtest.h>
#include <filesystem>

#include "ignite/scene/scene.hpp"
#include "ignite/scene/scene_manager.hpp"
#include "ignite/scene/entity.hpp"
#include "ignite/scene/component.hpp"
#include "ignite/serializer/entity_serializer.hpp"
#include "ignite/serializer/serializer.hpp"
#include "ignite/physics/3d/jolt/jolt_physics.hpp"
#include "ignite/core/vfs/vfs.hpp"
#include "ignite/project/project.hpp"

using namespace ignite;

namespace
{
    Ref<Project> CreateM0TestProject(const std::string &name)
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
}

TEST(PieDeterminismAndLifecycleTests, IsRunningIncludesPausedAndStopCleansUp)
{
    Ref<Project> project = CreateM0TestProject("M0PieLifecycle");
    ASSERT_NE(project, nullptr);

    Ref<Scene> scene = CreateRef<Scene>(project.get());
    scene->OnStart(ESceneState::Play);
    EXPECT_TRUE(scene->IsRunning());
    EXPECT_TRUE(scene->IsPlaying());

    scene->Pause();
    EXPECT_TRUE(scene->IsPaused());
    EXPECT_TRUE(scene->IsRunning());

    // Schedule a task to verify Stop() from Paused clears scheduler
    bool fired = false;
    scene->GetScriptScheduler().ScheduleAfter(0.5f, [&fired]() { fired = true; });
    EXPECT_EQ(scene->GetScriptScheduler().GetActiveTaskCount(), 1u);

    scene->OnStop();
    EXPECT_TRUE(scene->IsStopped());
    EXPECT_FALSE(scene->IsRunning());
    EXPECT_EQ(scene->GetScriptScheduler().GetActiveTaskCount(), 0u);
    EXPECT_FALSE(fired);

    scene.reset();
    project.reset();
    Project::CloseActive();
}

TEST(PieDeterminismAndLifecycleTests, StepFrameAdvancesExactlyOneFrameWhilePaused)
{
    Ref<Project> project = CreateM0TestProject("M0PieStep");
    ASSERT_NE(project, nullptr);

    Ref<Scene> scene = CreateRef<Scene>(project.get());
    scene->OnStart(ESceneState::Play);
    scene->Pause();
    EXPECT_FALSE(scene->HasPendingStepFrame());

    int ticks = 0;
    scene->GetScriptScheduler().ScheduleAfter(0.01f, [&ticks]() { ++ticks; });

    scene->StepFrame(1);
    EXPECT_TRUE(scene->HasPendingStepFrame());

    // Mirror EditorHostLayer case ESceneState::Paused
    scene->OnFixedUpdateRuntimeSimulate(true);
    scene->OnUpdateRuntimeSimulate(1.0f / 60.0f);

    EXPECT_FALSE(scene->HasPendingStepFrame());
    EXPECT_EQ(ticks, 1);

    scene->OnStop();
    scene.reset();
    project.reset();
    Project::CloseActive();
}

TEST(CharacterControllerTriggerAndQueryTests, InnerBodyTriggersSensorAndSpatialQueries)
{
    physics::JoltPhysics phys;
    physics::Physics3DSettings settings;
    phys.SimulationStart(settings);

    const uint64_t kCharId = 1001;
    const uint64_t kTriggerId = 2002;

    // Create a sensor trigger volume at origin
    physics::RigidBodyDesc trigDesc;
    trigDesc.bodyType = physics::BodyType::Static;
    trigDesc.isSensor = true;
    trigDesc.layer = 5; // Trigger layer
    physics::BoxColliderDesc boxDesc;
    boxDesc.halfExtents = glm::vec3(2.0f, 2.0f, 2.0f);
    auto boxCol = phys.CreateBoxCollider(boxDesc);
    auto trigBody = phys.CreateStaticBody(trigDesc, { glm::vec3(0.0f, 1.0f, 0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f) }, kTriggerId, boxCol);
    ASSERT_NE(trigBody, nullptr);

    // Create character controller with custom step/stick/layer outside trigger
    physics::CharacterControllerDesc ccDesc;
    ccDesc.radius = 0.4f;
    ccDesc.halfHeight = 0.6f;
    ccDesc.maxStepHeight = 0.55f;
    ccDesc.stickToFloorStepDown = 0.5f;
    ccDesc.layer = 3; // Player layer
    auto cc = phys.CreateCharacterController(ccDesc, kCharId);
    ASSERT_NE(cc, nullptr);
    EXPECT_EQ(cc->GetLayer(), 3u);

    // Place character inside trigger volume and verify spatial queries hit its inner body
    cc->SetPosition(glm::vec3(0.0f, 1.0f, 0.0f));
    cc->Move(glm::vec3(0.1f, 0.0f, 0.0f), 1.0f / 60.0f);
    phys.Simulate(1.0f / 60.0f);

    std::vector<uint64_t> overlaps;
    EXPECT_TRUE(phys.OverlapSphere(glm::vec3(0.0f, 1.0f, 0.0f), 1.0f, overlaps));
    EXPECT_NE(std::find(overlaps.begin(), overlaps.end(), kCharId), overlaps.end());

    RaycastHit rayHit;
    const bool hitChar = phys.Raycast(Ray{ glm::vec3(-5.0f, 1.0f, 0.0f), glm::vec3(1.0f, 0.0f, 0.0f) }, rayHit, 10.0f, (1u << 3));
    EXPECT_TRUE(hitChar);
    EXPECT_EQ(rayHit.userData, kCharId);

    RaycastHit sphereHit;
    const bool shHit = phys.SphereCast(glm::vec3(-5.0f, 1.0f, 0.0f), 0.25f, glm::vec3(1.0f, 0.0f, 0.0f), sphereHit, 10.0f, (1u << 3));
    EXPECT_TRUE(shHit);
    EXPECT_EQ(sphereHit.userData, kCharId);

    phys.SimulationStop();
}

TEST(AIPerceptionAndSchedulerTests, BehaviorTreePerceptionConfigRoundTripsAndNoiseBroadcasts)
{
    Ref<Project> project = CreateM0TestProject("M0AIPerception");
    ASSERT_NE(project, nullptr);

    Ref<Scene> scene = CreateRef<Scene>(project.get());
    Entity bot = SceneManager::CreateEmptyEntity(scene.get(), "Bot");
    bot.GetTransform().world.translation = glm::vec3(0.0f, 0.0f, 0.0f);
    auto &btc = bot.AddComponent<BehaviorTreeComponent>();
    btc.autoUpdatePerception = true;
    btc.perception.config.sightRange = 27.5f;
    btc.perception.config.sightHalfAngleDeg = 42.0f;
    btc.perception.config.hearingRange = 19.0f;
    btc.perception.config.alertDecaySeconds = 7.5f;

    // Emit noise within range -> bot hears it
    scene->EmitNoiseStimulus(glm::vec3(8.0f, 0.0f, 0.0f), 5.0f, 99999u);
    EXPECT_TRUE(btc.perception.state.hasHeardSound);
    EXPECT_NEAR(btc.perception.state.lastHeardPos.x, 8.0f, 1e-4f);

    // Serialize & deserialize round-trip
    const std::filesystem::path sceneFile = project->GetDirectory() / "ai_rt.ixscene";
    {
        Serializer sr(sceneFile);
        EntitySerializer::SerializeEntity(sr, bot);
        sr.Serialize();
    }

    Ref<Scene> loaded = CreateRef<Scene>(project.get());
    {
        JsonNode root = Serializer::Deserialize(sceneFile);
        EntitySerializer::DeserializeEntity(root, loaded.get(), project.get());
    }

    Entity loadedBot = SceneManager::GetEntity(loaded.get(), "Bot");
    ASSERT_TRUE(loadedBot.IsValid());
    ASSERT_TRUE(loadedBot.HasComponent<BehaviorTreeComponent>());
    const auto &lbtc = loadedBot.GetComponent<BehaviorTreeComponent>();
    EXPECT_TRUE(lbtc.autoUpdatePerception);
    EXPECT_FLOAT_EQ(lbtc.perception.config.sightRange, 27.5f);
    EXPECT_FLOAT_EQ(lbtc.perception.config.sightHalfAngleDeg, 42.0f);
    EXPECT_FLOAT_EQ(lbtc.perception.config.hearingRange, 19.0f);
    EXPECT_FLOAT_EQ(lbtc.perception.config.alertDecaySeconds, 7.5f);

    loaded.reset();
    scene.reset();
    project.reset();
    Project::CloseActive();
}
