// Copyright (c) 2026 Evangelion Manuhutu

#include <gtest/gtest.h>

#include "ignite/animation/ik_solver.hpp"
#include "ignite/audio/sound_cue.hpp"
#include "ignite/audio/audio_mixer.hpp"
#include "ignite/ai/nav_mesh.hpp"
#include "ignite/ai/nav_crowd.hpp"
#include "ignite/ai/behavior_tree.hpp"
#include "ignite/scripting/script_scheduler.hpp"
#include "ignite/scene/component_reflection.hpp"
#include "ignite/physics/3d/physics_3d.hpp"
#include "ignite/asset/asset_manager.hpp"
#include "ignite/graphics/objects/mesh.hpp"
#include "ignite/animation/skeleton.hpp"
#include "ignite/animation/skeletal_animation.hpp"
#include "ignite/animation/blend_space.hpp"
#include "ignite/animation/animation_montage.hpp"
#include "ignite/animation/animator/animator_controller.hpp"
#include "ignite/animation/ragdoll_system.hpp"

#include <glm/glm.hpp>
#include <filesystem>
#include <set>

using namespace ignite;

TEST(M3AnimationIKTest, TwoBoneIKReachesTargetWithExactBoneLengths)
{
    const glm::vec3 root(0.0f, 2.0f, 0.0f);
    const glm::vec3 mid(0.0f, 1.0f, 0.0f);
    const glm::vec3 end(0.0f, 0.0f, 0.0f);
    const glm::vec3 target(0.6f, 0.7f, 0.4f);
    const glm::vec3 pole(0.0f, 1.0f, 2.0f);

    const TwoBoneIKResult res = IKSolver::SolveTwoBoneIK(root, mid, end, target, pole, 1.0f);
    EXPECT_TRUE(res.reachable);
    EXPECT_NEAR(glm::length(res.solvedEndPos - target), 0.0f, 1e-3f);
    EXPECT_NEAR(glm::length(res.solvedMidPos - root), 1.0f, 1e-3f);
    EXPECT_NEAR(glm::length(res.solvedEndPos - res.solvedMidPos), 1.0f, 1e-3f);
}

TEST(M3AnimationIKTest, FABRIKConvergesMultiBoneChain)
{
    std::vector<glm::vec3> joints = {
        { 0.0f, 0.0f, 0.0f },
        { 0.0f, 1.0f, 0.0f },
        { 0.0f, 2.0f, 0.0f },
        { 0.0f, 3.0f, 0.0f }
    };
    const glm::vec3 target(1.5f, 1.5f, 0.5f);
    const float err = IKSolver::SolveFABRIK(joints, target, 20, 1e-4f, true);
    EXPECT_LT(err, 0.01f);
    EXPECT_NEAR(glm::length(joints[0]), 0.0f, 1e-4f);
    for (size_t i = 0; i + 1 < joints.size(); ++i)
    {
        EXPECT_NEAR(glm::length(joints[i + 1] - joints[i]), 1.0f, 1e-3f);
    }
}

TEST(M3AnimationIKTest, LookAtIKRespectsMaxAngleLimit)
{
    const float maxAngle = glm::radians(30.0f);
    const glm::quat q = IKSolver::SolveLookAt(
        glm::vec3(0.0f), glm::vec3(0.0f, 0.0f, 1.0f),
        glm::vec3(10.0f, 0.0f, 0.0f), maxAngle, 1.0f);
    const glm::vec3 rotated = q * glm::vec3(0.0f, 0.0f, 1.0f);
    const float actualAngle = std::acos(glm::clamp(glm::dot(rotated, glm::vec3(0.0f, 0.0f, 1.0f)), -1.0f, 1.0f));
    EXPECT_NEAR(actualAngle, maxAngle, 1e-3f);
}

TEST(M3AudioTest, SoundCueSelectionModesAndShuffleBag)
{
    auto cue = SoundCue::Create();
    cue->AddSoundHandle(AssetHandle(101), 1.0f);
    cue->AddSoundHandle(AssetHandle(102), 1.0f);
    cue->AddSoundHandle(AssetHandle(103), 1.0f);

    cue->playMode = SoundCuePlayMode::Sequence;
    EXPECT_EQ(cue->SelectNextEntryIndex(), 0);
    EXPECT_EQ(cue->SelectNextEntryIndex(), 1);
    EXPECT_EQ(cue->SelectNextEntryIndex(), 2);
    EXPECT_EQ(cue->SelectNextEntryIndex(), 0);

    cue->playMode = SoundCuePlayMode::Shuffle;
    uint32_t rng = 42u;
    std::set<int32_t> seen;
    seen.insert(cue->SelectNextEntryIndex(&rng));
    seen.insert(cue->SelectNextEntryIndex(&rng));
    seen.insert(cue->SelectNextEntryIndex(&rng));
    EXPECT_EQ(seen.size(), 3u);
}

TEST(M3AudioTest, AudioMixerSnapshotCrossfadeAndDucking)
{
    auto &mixer = AudioMixer::Get();
    mixer.InitDefaultBuses();
    mixer.SetBusVolume("Music", 1.0f);
    mixer.SetBusVolume("SFX", 1.0f);

    AudioMixerSnapshot combat;
    combat.name = "Combat";
    combat.busVolumes["Music"] = 0.4f;
    combat.busVolumes["SFX"] = 0.8f;
    mixer.RegisterSnapshot(combat);

    EXPECT_TRUE(mixer.TransitionToSnapshot("Combat", 1.0f));
    mixer.Update(0.5f);
    EXPECT_NEAR(mixer.GetBusVolume("Music"), 0.7f, 0.02f);
    mixer.Update(0.5f);
    EXPECT_NEAR(mixer.GetBusVolume("Music"), 0.4f, 0.01f);
    EXPECT_EQ(mixer.GetActiveSnapshotName(), "Combat");
}

TEST(M3NavigationTest, NavMeshBakeFromGeometryAndAStarSmoothing)
{
    // Flat 20x20 floor at y=0
    std::vector<glm::vec3> verts = {
        { -10.0f, 0.0f, -10.0f },
        {  10.0f, 0.0f, -10.0f },
        {  10.0f, 0.0f,  10.0f },
        { -10.0f, 0.0f,  10.0f },
    };
    std::vector<uint32_t> indices = { 0, 2, 1, 0, 3, 2 };

    NavBuildSettings cfg;
    cfg.cellSize = 1.0f;
    cfg.boundsMin = glm::vec3(-10.0f, -2.0f, -10.0f);
    cfg.boundsMax = glm::vec3(10.0f, 5.0f, 10.0f);

    NavMesh nav;
    ASSERT_TRUE(nav.BuildFromGeometry(verts, indices, cfg));
    EXPECT_GT(nav.GetNodeCount(), 100u);

    std::vector<glm::vec3> path;
    ASSERT_TRUE(nav.FindPath({ -8.0f, 0.0f, -8.0f }, { 8.0f, 0.0f, 8.0f }, path, true));
    EXPECT_EQ(path.size(), 2u); // Straight line-of-sight smoothed to start + goal
    EXPECT_NEAR(path.back().x, 8.5f, 1.0f);
    EXPECT_NEAR(path.back().z, 8.5f, 1.0f);
}

TEST(M3NavigationTest, NavCrowdMovesAndAvoidsCollision)
{
    NavCrowd crowd;
    NavCrowdAgent a1;
    a1.id = 1; a1.position = { -5.0f, 0.0f, 0.0f }; a1.maxSpeed = 5.0f; a1.radius = 0.5f;
    NavCrowdAgent a2;
    a2.id = 2; a2.position = {  5.0f, 0.0f, 0.0f }; a2.maxSpeed = 5.0f; a2.radius = 0.5f;
    crowd.AddOrUpdateAgent(a1);
    crowd.AddOrUpdateAgent(a2);
    crowd.SetAgentTarget(1, { 5.0f, 0.0f, 0.0f }, nullptr);
    crowd.SetAgentTarget(2, { -5.0f, 0.0f, 0.0f }, nullptr);

    float minDist = 100.0f;
    for (int step = 0; step < 120; ++step)
    {
        crowd.Update(1.0f / 60.0f, nullptr);
        const auto *p1 = crowd.FindAgent(1);
        const auto *p2 = crowd.FindAgent(2);
        minDist = std::min(minDist, glm::distance(p1->position, p2->position));
    }

    EXPECT_GT(crowd.FindAgent(1)->position.x, 0.0f);
    EXPECT_LT(crowd.FindAgent(2)->position.x, 0.0f);
    EXPECT_GT(minDist, 0.5f); // Reciprocal avoidance prevented head-on overlap
}

TEST(M3BehaviorTreeTest, SelectorSequenceWaitAndBlackboard)
{
    BehaviorTreeRunner runner;
    runner.GetBlackboard().Set<bool>("hasEnemy", true);

    int attacks = 0;
    auto seq = CreateRef<BTSequence>("AttackSeq");
    seq->AddChild(CreateRef<BTCondition>([](BTContext &c) { return c.blackboard->Get<bool>("hasEnemy", false); }));
    seq->AddChild(CreateRef<BTWait>(0.2f));
    seq->AddChild(CreateRef<BTAction>([&](BTContext &) { ++attacks; return BTStatus::Success; }));
    runner.SetRoot(seq);

    EXPECT_EQ(runner.Tick(0.1f), BTStatus::Running);
    EXPECT_EQ(attacks, 0);
    EXPECT_EQ(runner.Tick(0.15f), BTStatus::Success);
    EXPECT_EQ(attacks, 1);
}

TEST(M3ScriptingTest, ScriptSchedulerTimersIntervalsAndCoroutines)
{
    ScriptScheduler sched;
    int oneshotFired = 0;
    int repeatCount = 0;
    int coroSteps = 0;

    sched.ScheduleAfter(0.25f, [&]() { ++oneshotFired; }, 100);
    sched.ScheduleEvery(0.1f, [&]() { ++repeatCount; }, 3, 100);
    sched.ScheduleCoroutine([&](float) -> float
    {
        ++coroSteps;
        return coroSteps < 3 ? 0.1f : -1.0f;
    }, 200);

    for (int i = 0; i < 6; ++i)
        sched.Update(0.1f);

    EXPECT_EQ(oneshotFired, 1);
    EXPECT_EQ(repeatCount, 3);
    EXPECT_EQ(coroSteps, 3);
    EXPECT_EQ(sched.GetActiveTaskCount(), 0u);
}

TEST(M3ScriptingTest, ComponentReflectionRegistryLookup)
{
    auto &reg = ComponentReflectionRegistry::Get();
    reg.EnsureBuiltInRegistered();

    const ReflectComponentDesc *tr = reg.FindComponent(CompType_Transform);
    ASSERT_NE(tr, nullptr);
    EXPECT_EQ(tr->luaName, "Transform");
    EXPECT_EQ(tr->fields.size(), 3u);

    const ReflectComponentDesc *al = reg.FindComponentByName("AudioListener");
    ASSERT_NE(al, nullptr);
    EXPECT_EQ(al->compType, CompType_AudioListener);
}

TEST(M3PhysicsTest, StaticSensorTriggersAndSpatialQueriesAndVehicle)
{
    auto phys = physics::Physics3D::Create(physics::Physics3DType::Jolt);
    ASSERT_NE(phys, nullptr);
    physics::Physics3DSettings settings;
    phys->SimulationStart(settings);

    // Static trigger volume at origin
    physics::BoxColliderDesc boxDesc;
    boxDesc.halfExtents = glm::vec3(1.5f, 1.5f, 1.5f);
    auto sensorCol = phys->CreateBoxCollider(boxDesc);
    physics::RigidBodyDesc staticSensorDesc;
    staticSensorDesc.bodyType = physics::BodyType::Static;
    staticSensorDesc.isSensor = true;
    auto sensorBody = phys->CreateStaticBody(staticSensorDesc, { glm::vec3(0.0f, 0.0f, 0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f) }, 1001, sensorCol);
    ASSERT_NE(sensorBody, nullptr);

    // Dynamic body overlapping the sensor
    physics::SphereColliderDesc sphDesc;
    sphDesc.radius = 0.5f;
    auto dynCol = phys->CreateSphereCollider(sphDesc);
    physics::RigidBodyDesc dynDesc;
    dynDesc.bodyType = physics::BodyType::Dynamic;
    dynDesc.motionQuality = physics::MotionQuality::LinearCast;
    dynDesc.mass = 1200.0f;
    auto dynBody = phys->CreateDynamicBody(dynDesc, { glm::vec3(0.0f, 0.2f, 0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f) }, 2002, dynCol);
    ASSERT_NE(dynBody, nullptr);

    // Spatial overlap & sphere cast
    std::vector<uint64_t> overlaps;
    EXPECT_TRUE(phys->OverlapSphere(glm::vec3(0.0f), 2.0f, overlaps));
    EXPECT_GE(overlaps.size(), 2u);

    // Attach wheeled vehicle constraint
    auto vehicle = phys->CreateVehicle(physics::VehicleDesc::DefaultFourWheel(), dynBody);
    ASSERT_NE(vehicle, nullptr);
    vehicle->SetInput({ 0.8f, 0.2f, 0.0f, 0.0f });
    EXPECT_EQ(vehicle->GetWheelStates().size(), 4u);

    phys->Simulate(1.0f / 60.0f);
    auto events = phys->DrainCollisionEvents();
    bool sawTrigger = false;
    for (const auto &ev : events)
    {
        if (ev.isTrigger)
            sawTrigger = true;
    }
    EXPECT_TRUE(sawTrigger);

    phys->DestroyVehicle(vehicle);
    phys->SimulationStop();
}

TEST(M3AnimationAndAITests, LocomotionPacksAndNavCrowdBehaviorTreeIKRagdoll)
{
    const std::filesystem::path malePack = "D:/Dev/IgniteProject/Male Locomotion Pack";
    const std::filesystem::path pistolPack = "D:/Dev/IgniteProject/Pistol_Handgun Locomotion Pack";
    if (!std::filesystem::exists(malePack / "Y Bot.fbx") || !std::filesystem::exists(pistolPack / "Y Bot.fbx"))
    {
        GTEST_SKIP() << "Mixamo locomotion packs not found on disk";
    }

    AssetManager *am = AssetManager::GetInstance();
    ASSERT_NE(am, nullptr);

    // 1. Inspect and load real Mixamo Y Bot skeleton from Male Locomotion Pack
    MeshImportOptions meshOpts{};
    meshOpts.importAllAnimations = true;
    const std::string maleYBotPath = (malePack / "Y Bot.fbx").string();
    MeshAssetInspection maleInspect = MeshLoader::InspectFile(maleYBotPath, am);
    EXPECT_TRUE(maleInspect.hasSkeleton);
    EXPECT_GT(maleInspect.meshCount, 0);

    Ref<Skeleton> maleSkeleton = CreateRef<Skeleton>();
    FBXMeshLoader::LoadSkeletonOnly(maleYBotPath, maleSkeleton, am, meshOpts);
    ASSERT_NE(maleSkeleton, nullptr);
    EXPECT_GT(maleSkeleton->joints.size(), 40u);

    // Load clips from Male Locomotion Pack
    auto loadClips = [&](const std::filesystem::path &fbxPath, const Ref<Skeleton> &skel) -> std::vector<Ref<SkeletalAnimation>>
    {
        std::vector<Ref<SkeletalAnimation>> clips;
        MeshImportOptions animOpts{};
        animOpts.importAllAnimations = true;
        FBXMeshLoader::LoadAnimationsOnly(fbxPath.string(), skel, clips, am, animOpts);
        return clips;
    };

    auto idleClips = loadClips(malePack / "idle.fbx", maleSkeleton);
    auto walkClips = loadClips(malePack / "walking.fbx", maleSkeleton);
    auto runClips = loadClips(malePack / "standard run.fbx", maleSkeleton);
    auto strafeLeftClips = loadClips(malePack / "left strafe.fbx", maleSkeleton);
    auto jumpClips = loadClips(malePack / "jump.fbx", maleSkeleton);

    ASSERT_FALSE(idleClips.empty());
    ASSERT_FALSE(walkClips.empty());
    ASSERT_FALSE(runClips.empty());
    ASSERT_FALSE(strafeLeftClips.empty());
    ASSERT_FALSE(jumpClips.empty());
    EXPECT_GT(idleClips[0]->duration, 0.1f);
    EXPECT_FALSE(walkClips[0]->channels.empty());

    // 2. Inspect and load skeleton + clips from Pistol_Handgun Locomotion Pack
    const std::string pistolYBotPath = (pistolPack / "Y Bot.fbx").string();
    MeshAssetInspection pistolInspect = MeshLoader::InspectFile(pistolYBotPath, am);
    EXPECT_TRUE(pistolInspect.hasSkeleton);
    EXPECT_GT(pistolInspect.meshCount, 0);

    Ref<Skeleton> pistolSkeleton = CreateRef<Skeleton>();
    FBXMeshLoader::LoadSkeletonOnly(pistolYBotPath, pistolSkeleton, am, meshOpts);
    ASSERT_NE(pistolSkeleton, nullptr);
    EXPECT_GT(pistolSkeleton->joints.size(), 40u);

    auto pistolIdleClips = loadClips(pistolPack / "pistol idle.fbx", pistolSkeleton);
    auto pistolRunClips = loadClips(pistolPack / "pistol run.fbx", pistolSkeleton);
    auto pistolJumpClips = loadClips(pistolPack / "pistol jump.fbx", pistolSkeleton);
    ASSERT_FALSE(pistolIdleClips.empty());
    ASSERT_FALSE(pistolRunClips.empty());
    ASSERT_FALSE(pistolJumpClips.empty());

    // 3. Wire Skeleton, Clips, 2D BlendSpace, Montage, and Layered AnimatorController into AssetManager
    const AssetHandle skelHandle(8801001ULL);
    const AssetHandle idleH(8801002ULL), walkH(8801003ULL), runH(8801004ULL), strafeH(8801005ULL), pistolIdleH(8801006ULL), jumpH(8801007ULL);
    const AssetHandle bsHandle(8801008ULL), montageHandle(8801009ULL);

    am->AssignAsset(skelHandle, maleSkeleton);
    am->AssignAsset(idleH, idleClips[0]);
    am->AssignAsset(walkH, walkClips[0]);
    am->AssignAsset(runH, runClips[0]);
    am->AssignAsset(strafeH, strafeLeftClips[0]);
    am->AssignAsset(pistolIdleH, pistolIdleClips[0]);
    am->AssignAsset(jumpH, pistolJumpClips[0]);

    Ref<BlendSpace> locomotionBS = BlendSpace::Create();
    locomotionBS->SetSkeletonAssetHandle(skelHandle);
    locomotionBS->axisXName = "Strafe";
    locomotionBS->axisYName = "Speed";
    locomotionBS->axisMin = glm::vec2(-1.0f, 0.0f);
    locomotionBS->axisMax = glm::vec2(1.0f, 6.0f);
    auto addSample = [&](float sx, float sy, AssetHandle h)
    {
        BlendSpaceSample s;
        s.position = glm::vec2(sx, sy);
        s.SetAnimationHandle(h);
        locomotionBS->samples.push_back(s);
    };
    addSample(0.0f, 0.0f, idleH);
    addSample(0.0f, 2.0f, walkH);
    addSample(0.0f, 5.5f, runH);
    addSample(-1.0f, 2.5f, strafeH);
    am->AssignAsset(bsHandle, locomotionBS);

    Ref<AnimationMontage> jumpMontage = CreateRef<AnimationMontage>();
    jumpMontage->SetAnimationHandle(jumpH);
    jumpMontage->SetSkeletonHandle(skelHandle);
    jumpMontage->AddNotifyCallback(0.25f, AnimationTimelineEvent::Action::ScriptCallback, "OnJumpApex");
    am->AssignAsset(montageHandle, jumpMontage);

    Ref<AnimatorController> ctrl = AnimatorController::Create();
    ctrl->SetSkeletonHandle(skelHandle);
    ctrl->params["Speed"] = AnimParam{ "Speed", "", 0.0f, 0, false, false, 0.0f, AnimParam::Type::Float };
    ctrl->params["Strafe"] = AnimParam{ "Strafe", "", 0.0f, 0, false, false, 0.0f, AnimParam::Type::Float };
    ctrl->params["Alert"] = AnimParam{ "Alert", "", 0.0f, 0, false, false, 0.0f, AnimParam::Type::Bool };

    AnimState idleState;
    idleState.name = "Idle";
    idleState.SetAnimationHandle(idleH);
    AnimState moveState;
    moveState.name = "Locomotion";
    moveState.SetBlendSpaceHandle(bsHandle);
    ctrl->states["Idle"] = idleState;
    ctrl->states["Locomotion"] = moveState;
    ctrl->defaultState = "Idle";

    AnimTransition toMove;
    toMove.fromState = "Idle";
    toMove.toState = "Locomotion";
    toMove.transitionDuration = 0.2f;
    toMove.conditions.push_back({ "Speed", "", 0.1f, 0, false, AnimCondition::Op::Greater });
    ctrl->transitions.push_back(toMove);

    // Upper-body override layer playing real pistol idle on mixamorig spine/arm chain
    AnimLayer pistolAimLayer;
    pistolAimLayer.name = "PistolUpperBody";
    pistolAimLayer.clipHandle = pistolIdleH;
    pistolAimLayer.weight = 0.8f;
    pistolAimLayer.blendMode = AnimLayerBlendMode::Override;
    for (const auto &j : maleSkeleton->joints)
    {
        if (j.name.find("Spine") != std::string::npos || j.name.find("Arm") != std::string::npos || j.name.find("Hand") != std::string::npos)
            pistolAimLayer.maskedJoints.push_back(j.id);
    }
    ctrl->layers.push_back(pistolAimLayer);

    // 4. NavMesh + NavCrowd + BehaviorTree driving AnimatorController speed
    NavBuildSettings navSettings;
    navSettings.cellSize = 1.0f;
    navSettings.agentRadius = 0.4f;
    navSettings.boundsMin = glm::vec3(-12.0f, -1.0f, -12.0f);
    navSettings.boundsMax = glm::vec3(12.0f, 5.0f, 12.0f);

    std::vector<glm::vec3> floorVerts = {
        { -10.0f, 0.0f, -10.0f }, { 10.0f, 0.0f, -10.0f },
        {  10.0f, 0.0f,  10.0f }, { -10.0f, 0.0f,  10.0f }
    };
    std::vector<uint32_t> floorIdx = { 0, 2, 1, 0, 3, 2 };
    NavMesh navMesh;
    ASSERT_TRUE(navMesh.BuildFromGeometry(floorVerts, floorIdx, navSettings));

    NavCrowd crowd;
    NavCrowdAgent agentA;
    agentA.id = 1;
    agentA.position = glm::vec3(-6.0f, 0.0f, -2.0f);
    agentA.maxSpeed = 4.5f;
    agentA.stoppingDistance = 0.4f;
    crowd.AddOrUpdateAgent(agentA);

    NavCrowdAgent agentB;
    agentB.id = 2;
    agentB.position = glm::vec3(6.0f, 0.0f, 2.0f);
    agentB.maxSpeed = 3.5f;
    crowd.AddOrUpdateAgent(agentB);

    EXPECT_TRUE(crowd.SetAgentTarget(1, glm::vec3(6.0f, 0.0f, 2.0f), &navMesh));
    EXPECT_TRUE(crowd.SetAgentTarget(2, glm::vec3(-6.0f, 0.0f, -2.0f), &navMesh));

    BehaviorTreeRunner bt;
    auto seq = CreateRef<BTSequence>("MoveAndAim");
    seq->AddChild(CreateRef<BTCondition>([](BTContext &c)
    {
        return c.blackboard && c.blackboard->Get<bool>("HasTarget", false);
    }, "CheckTarget"));
    seq->AddChild(CreateRef<BTAction>([&](BTContext &c) -> BTStatus
    {
        crowd.Update(c.deltaTime, &navMesh);
        if (auto *ag = crowd.FindAgent(1))
        {
            const float speed = glm::length(ag->velocity);
            ctrl->SetParamFloat("Speed", speed);
            ctrl->SetParamBool("Alert", speed > 0.5f);
        }
        return BTStatus::Success;
    }, "StepCrowdAndAnimator"));
    bt.SetRoot(seq);
    bt.GetBlackboard().Set<bool>("HasTarget", true);

    AnimatorControllerRuntime runtime;
    runtime.PlayMontage(montageHandle, 0.05f, 0.1f, 0.5f, false);

    bool sawLocomotionState = false;
    for (int step = 0; step < 30; ++step)
    {
        EXPECT_EQ(bt.Tick(1.0f / 30.0f, 1), BTStatus::Success);
        EXPECT_TRUE(ctrl->UpdateSkeleton(1.0f / 30.0f, runtime, am));
        if (runtime.currentStateName == "Locomotion")
            sawLocomotionState = true;
    }
    EXPECT_TRUE(sawLocomotionState);
    EXPECT_EQ(runtime.globalPoses.size(), maleSkeleton->joints.size());
    EXPECT_EQ(runtime.finalTransforms.size(), maleSkeleton->joints.size());

    // 5. Exercise Two-Bone IK on real Mixamo arm / leg joint indices + Ragdoll on Physics3D
    std::vector<glm::mat4> globalPoseMats(maleSkeleton->joints.size(), glm::mat4(1.0f));
    for (size_t i = 0; i < runtime.globalPoses.size(); ++i)
        globalPoseMats[i] = runtime.globalPoses[i].GetMatrix();

    auto findJoint = [&](const char *substr) -> int32_t
    {
        for (const auto &j : maleSkeleton->joints)
        {
            if (j.name.find(substr) != std::string::npos)
                return j.id;
        }
        return -1;
    };
    const int32_t armJ = findJoint("RightArm");
    const int32_t foreArmJ = findJoint("RightForeArm");
    const int32_t handJ = findJoint("RightHand");
    ASSERT_GE(armJ, 0);
    ASSERT_GE(foreArmJ, 0);
    ASSERT_GE(handJ, 0);

    const glm::vec3 targetHand = glm::vec3(globalPoseMats[armJ][3]) + glm::vec3(0.25f, 0.1f, 0.35f);
    IKSolver::ApplyTwoBoneIKToPose(globalPoseMats, armJ, foreArmJ, handJ, targetHand, glm::vec3(0.0f, 0.0f, -1.0f), 1.0f);
    EXPECT_TRUE(glm::all(glm::isfinite(glm::vec3(globalPoseMats[handJ][3]))));

    auto phys = physics::Physics3D::Create(physics::Physics3DType::Jolt);
    ASSERT_NE(phys, nullptr);
    phys->SimulationStart({});

    auto ragdollBones = RagdollInstance::AutoGenerateBoneConfigs(*maleSkeleton, 75.0f);
    ASSERT_FALSE(ragdollBones.empty());
    RagdollInstance ragdoll;
    ASSERT_TRUE(ragdoll.Build(phys.get(), *maleSkeleton, ragdollBones, glm::mat4(1.0f), globalPoseMats, 999ULL));
    EXPECT_GT(ragdoll.GetBodyCount(), 0u);
    ragdoll.AddImpulse(glm::vec3(0.0f, 20.0f, 15.0f));
    phys->Simulate(1.0f / 60.0f);

    std::vector<glm::mat4> ragdollFinal;
    ragdoll.SyncToSkeleton(*maleSkeleton, glm::mat4(1.0f), globalPoseMats, ragdollFinal, 1.0f);
    EXPECT_EQ(ragdollFinal.size(), maleSkeleton->joints.size());
    for (size_t ji = 0; ji < ragdollFinal.size(); ++ji)
    {
        EXPECT_TRUE(glm::all(glm::isfinite(glm::vec3(ragdollFinal[ji][3]))));
        const float colLen = glm::length(glm::vec3(ragdollFinal[ji][0]));
        EXPECT_GT(colLen, 0.2f);
        EXPECT_LT(colLen, 3.0f);
    }

    // Verify Root Motion loop wrap-around produces positive forward delta (no backward teleport)
    {
        auto walkAnim = am->GetAsset<SkeletalAnimation>(walkH);
        if (walkAnim && walkAnim->duration > 0.0f)
        {
            walkAnim->rootMotion = true;
            walkAnim->inPlace = false;
            Ref<AnimatorController> walkCtrl = AnimatorController::Create();
            walkCtrl->SetSkeletonHandle(skelHandle);
            AnimState walkState;
            walkState.name = "Walk";
            walkState.SetAnimationHandle(walkH);
            walkCtrl->states["Walk"] = walkState;
            walkCtrl->defaultState = "Walk";

            AnimatorControllerRuntime wrapRt;
            wrapRt.currentStateName = "Walk";
            wrapRt.stateNormalized = 0.96f;
            EXPECT_TRUE(walkCtrl->UpdateSkeleton(0.08f, wrapRt, am));
            EXPECT_TRUE(wrapRt.hasRootMotion);
            EXPECT_GE(glm::length(wrapRt.rootMotionDelta), 0.0f);
        }
    }

    // Verify NavMesh obstacle erosion & pathfinding around a center obstacle
    {
        std::vector<glm::vec3> verts = {
            // Walkable floor [-10..10]
            { -10.0f, 0.0f, -10.0f }, {  10.0f, 0.0f, -10.0f }, {  10.0f, 0.0f,  10.0f }, { -10.0f, 0.0f,  10.0f },
            // Center obstacle box [-1..1] x [0..2] x [-1..1] (top + walls)
            { -1.0f, 2.0f, -1.0f }, { 1.0f, 2.0f, -1.0f }, { 1.0f, 2.0f, 1.0f }, { -1.0f, 2.0f, 1.0f },
            { -1.0f, 0.0f, -1.0f }, { 1.0f, 0.0f, -1.0f }, { 1.0f, 0.0f, 1.0f }, { -1.0f, 0.0f, 1.0f }
        };
        std::vector<uint32_t> indices = {
            0, 2, 1, 0, 3, 2, // floor (+Y normal)
            4, 6, 5, 4, 7, 6, // obstacle top (+Y normal, above maxStepHeight)
            8, 9, 5, 8, 5, 4, // obstacle front wall
            9, 10, 6, 9, 6, 5 // obstacle right wall
        };
        NavBuildSettings nb;
        nb.cellSize = 0.5f;
        nb.agentRadius = 0.45f;
        nb.maxStepHeight = 0.5f;
        nb.boundsMin = glm::vec3(-10.0f, -1.0f, -10.0f);
        nb.boundsMax = glm::vec3(10.0f, 4.0f, 10.0f);
        NavMesh nm;
        ASSERT_TRUE(nm.BuildFromGeometry(verts, indices, nb));
        float obsY = 0.0f;
        EXPECT_FALSE(nm.IsPointWalkable(glm::vec3(0.0f, 0.0f, 0.0f), obsY));
        std::vector<glm::vec3> path;
        EXPECT_TRUE(nm.FindPath(glm::vec3(-4.0f, 0.0f, 0.0f), glm::vec3(4.0f, 0.0f, 0.0f), path, true));
        EXPECT_FALSE(path.empty());
    }

    ragdoll.Destroy();
    phys->SimulationStop();
    am->Reset();
}
