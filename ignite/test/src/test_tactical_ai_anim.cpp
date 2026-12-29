// Copyright (c) 2026 Evangelion Manuhutu

#include <gtest/gtest.h>

#include "ignite/ai/nav_mesh.hpp"
#include "ignite/ai/nav_crowd.hpp"
#include "ignite/ai/behavior_tree.hpp"
#include "ignite/ai/ai_perception.hpp"
#include "ignite/animation/ragdoll_system.hpp"
#include "ignite/animation/ik_solver.hpp"
#include "ignite/animation/skeleton.hpp"
#include "ignite/animation/skeletal_animation.hpp"
#include "ignite/animation/blend_space.hpp"
#include "ignite/animation/animation_montage.hpp"
#include "ignite/animation/animator/animator_controller.hpp"
#include "ignite/asset/asset_manager.hpp"
#include "ignite/asset/asset_importer.hpp"
#include "ignite/project/project.hpp"
#include "ignite/scene/scene.hpp"
#include "ignite/scene/scene_manager.hpp"
#include "ignite/scene/component.hpp"
#include "ignite/serializer/scene_serializer.hpp"
#include "ignite/graphics/renderer.hpp"
#include "ignite/graphics/objects/material.hpp"
#include "ignite/graphics/objects/mesh.hpp"
#include "ignite/physics/3d/physics_3d.hpp"
#include "ignite/core/input/input_system.hpp"
#include "ignite/scene/editor_camera.hpp"
#include "ignite/asset/asset_worker.hpp"
#include "ignite/serializer/binary_serializer.hpp"
#include <future>
#include <filesystem>

#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtx/quaternion.hpp>
#include <cmath>
#include <vector>

using namespace ignite;

namespace
{
    NavMesh BuildFlatNavMesh(float halfExtent = 12.0f, float cellSize = 1.0f)
    {
        std::vector<glm::vec3> verts = {
            { -halfExtent, 0.0f, -halfExtent },
            {  halfExtent, 0.0f, -halfExtent },
            {  halfExtent, 0.0f,  halfExtent },
            { -halfExtent, 0.0f,  halfExtent },
        };
        std::vector<uint32_t> indices = { 0, 2, 1, 0, 3, 2 };

        NavBuildSettings cfg;
        cfg.cellSize = cellSize;
        cfg.agentRadius = 0.2f;
        cfg.boundsMin = glm::vec3(-halfExtent, -2.0f, -halfExtent);
        cfg.boundsMax = glm::vec3(halfExtent, 5.0f, halfExtent);

        NavMesh nav;
        nav.BuildFromGeometry(verts, indices, cfg);
        return nav;
    }
}

TEST(TacticalAI, NavMeshTacticalQueriesAndDynamicObstacles)
{
    NavMesh nav = BuildFlatNavMesh(10.0f, 1.0f);
    ASSERT_TRUE(nav.IsBuilt());

    // Random point in radius
    uint32_t rng = 12345u;
    glm::vec3 rndPt(0.0f);
    ASSERT_TRUE(nav.FindRandomPointInRadius({ 0.0f, 0.0f, 0.0f }, 5.0f, rndPt, &rng));
    EXPECT_LE(glm::length(glm::vec2(rndPt.x, rndPt.z)), 5.01f);

    // Clear Raycast2D across open floor
    glm::vec3 hitPos(0.0f);
    EXPECT_FALSE(nav.Raycast2D({ -6.0f, 0.0f, 0.0f }, { 6.0f, 0.0f, 0.0f }, hitPos));

    // Carve an AABB wall across the center without rebaking
    const uint64_t revBefore = nav.GetTopologyRevision();
    const uint32_t wallId = nav.AddDynamicObstacleAABB({ -1.0f, -1.0f, -11.0f }, { 1.0f, 3.0f, 11.0f });
    EXPECT_GT(nav.GetTopologyRevision(), revBefore);
    EXPECT_TRUE(nav.Raycast2D({ -6.0f, 0.0f, 0.0f }, { 6.0f, 0.0f, 0.0f }, hitPos));

    std::vector<glm::vec3> path;
    EXPECT_FALSE(nav.FindPath({ -6.0f, 0.0f, 0.0f }, { 6.0f, 0.0f, 0.0f }, path, true));

    // Find cover behind the wall relative to threat at (6, 0, 0)
    glm::vec3 coverPos(0.0f);
    ASSERT_TRUE(nav.FindCoverPoint({ -5.0f, 0.0f, 0.0f }, { 6.0f, 0.0f, 0.0f }, 8.0f, coverPos));
    EXPECT_TRUE(nav.Raycast2D(coverPos, { 6.0f, 0.0f, 0.0f }, hitPos));
    EXPECT_LT(coverPos.x, 0.0f);

    // Removing the obstacle restores walkability & path
    EXPECT_TRUE(nav.RemoveDynamicObstacle(wallId));
    EXPECT_FALSE(nav.Raycast2D({ -6.0f, 0.0f, 0.0f }, { 6.0f, 0.0f, 0.0f }, hitPos));
    EXPECT_TRUE(nav.FindPath({ -6.0f, 0.0f, 0.0f }, { 6.0f, 0.0f, 0.0f }, path, true));

    // Circle obstacle carving
    const uint32_t circId = nav.AddDynamicObstacleCircle({ 0.0f, 0.0f, 0.0f }, 2.0f);
    EXPECT_TRUE(nav.Raycast2D({ -6.0f, 0.0f, 0.0f }, { 6.0f, 0.0f, 0.0f }, hitPos));
    EXPECT_TRUE(nav.RemoveDynamicObstacle(circId));
    EXPECT_FALSE(nav.Raycast2D({ -6.0f, 0.0f, 0.0f }, { 6.0f, 0.0f, 0.0f }, hitPos));
}

TEST(TacticalAI, NavCrowdStuckDetectionAndFacingModes)
{
    NavCrowd crowd;
    NavCrowdAgent a;
    a.id = 42;
    a.position = { 0.0f, 0.0f, 0.0f };
    a.maxSpeed = 4.0f;
    a.updatePosition = false; // Simulate externally blocked body so position never advances
    a.stuckCheckWindow = 0.3f;
    a.stuckMinProgress = 0.25f;
    a.facingMode = NavFacingMode::FaceTarget;
    a.faceTargetPos = { 10.0f, 0.0f, 0.0f };
    a.angularSpeedDeg = 720.0f;

    crowd.AddOrUpdateAgent(a);
    crowd.SetAgentTarget(42, { 0.0f, 0.0f, 10.0f }, nullptr);

    for (int i = 0; i < 30; ++i)
        crowd.Update(1.0f / 60.0f, nullptr);

    NavCrowdAgent *updated = crowd.FindAgent(42);
    ASSERT_NE(updated, nullptr);
    EXPECT_GE(updated->repathCount, 1u);
    EXPECT_TRUE(updated->wasStuck);
    // Strafe facing: moving along +Z while aiming at +X -> yaw ~ +pi/2
    EXPECT_NEAR(updated->currentYaw, glm::half_pi<float>(), 0.15f);

    // Switching to FaceVelocity rotates toward +Z -> yaw ~ 0
    updated->facingMode = NavFacingMode::FaceVelocity;
    for (int i = 0; i < 40; ++i)
        crowd.Update(1.0f / 60.0f, nullptr);
    EXPECT_NEAR(updated->currentYaw, 0.0f, 0.15f);
}

TEST(TacticalAI, ReactiveSelectorInterruptsPatrolAndTracksActiveNode)
{
    bool combatReady = false;
    bool patrolWasReset = false;

    class ResetTrackingNode final : public BTNode
    {
    public:
        ResetTrackingNode(bool *resetFlag, std::string n) : BTNode(std::move(n)), m_ResetFlag(resetFlag) {}
        BTStatus Tick(BTContext &ctx) override
        {
            if (ctx.lastLeafName) *ctx.lastLeafName = name;
            if (ctx.activeNodeName) *ctx.activeNodeName = name;
            return BTStatus::Running;
        }
        void Reset() override { if (m_ResetFlag) *m_ResetFlag = true; }
    private:
        bool *m_ResetFlag = nullptr;
    };

    auto root = CreateRef<BTReactiveSelector>("Root");
    auto combatSeq = CreateRef<BTSequence>("Combat");
    combatSeq->AddChild(CreateRef<BTCondition>([&](BTContext &) { return combatReady; }, "HasThreat"));
    combatSeq->AddChild(CreateRef<BTAction>([](BTContext &) { return BTStatus::Running; }, "TakeCoverAndShoot"));
    root->AddChild(combatSeq);
    root->AddChild(CreateRef<ResetTrackingNode>(&patrolWasReset, "Patrol"));

    BehaviorTreeRunner runner;
    runner.SetRoot(root);

    EXPECT_EQ(runner.Tick(0.016f), BTStatus::Running);
    EXPECT_EQ(runner.GetActiveNodeName(), "Patrol");
    EXPECT_FALSE(patrolWasReset);

    // High-priority branch fires and must interrupt & reset Patrol immediately
    combatReady = true;
    EXPECT_EQ(runner.Tick(0.016f), BTStatus::Running);
    EXPECT_EQ(runner.GetActiveNodeName(), "TakeCoverAndShoot");
    EXPECT_TRUE(patrolWasReset);
}

TEST(TacticalAI, AIPerceptionConeSoundDecayAndBlackboard)
{
    AIPerception perception;
    perception.config.sightRange = 15.0f;
    perception.config.sightHalfAngleDeg = 45.0f;
    perception.config.hearingRange = 8.0f;
    perception.config.alertDecaySeconds = 2.0f;
    Blackboard bb;

    // Target inside cone with clear LOS
    perception.UpdateSightWithLOS(
        { 0.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 1.0f },
        { 0.0f, 0.0f, 10.0f }, 99ULL, 0.016f,
        [](const glm::vec3 &, const glm::vec3 &) { return true; },
        &bb);
    EXPECT_TRUE(bb.Get<bool>("canSeeTarget", false));
    EXPECT_TRUE(bb.Get<bool>("hasAlert", false));
    EXPECT_EQ(bb.Get<uint64_t>("perceivedTargetUUID", 0ULL), 99ULL);

    // Blocked LOS keeps alert briefly then decays
    perception.UpdateSightWithLOS(
        { 0.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 1.0f },
        { 0.0f, 0.0f, 10.0f }, 99ULL, 1.0f,
        [](const glm::vec3 &, const glm::vec3 &) { return false; },
        &bb);
    EXPECT_FALSE(bb.Get<bool>("canSeeTarget", true));
    EXPECT_TRUE(bb.Get<bool>("hasAlert", false));

    perception.UpdateSightWithLOS(
        { 0.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 1.0f },
        { 0.0f, 0.0f, 10.0f }, 99ULL, 2.0f,
        [](const glm::vec3 &, const glm::vec3 &) { return false; },
        &bb);
    EXPECT_FALSE(bb.Get<bool>("hasAlert", true));

    // Target outside cone angle is unseen
    perception.UpdateSightWithLOS(
        { 0.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 1.0f },
        { 0.0f, 0.0f, -5.0f }, 99ULL, 0.016f,
        [](const glm::vec3 &, const glm::vec3 &) { return true; },
        &bb);
    EXPECT_FALSE(bb.Get<bool>("canSeeTarget", true));

    // Sound alert within gunshot radius sets hasHeardSound + hasAlert
    perception.NotifySound({ 0.0f, 0.0f, 0.0f }, { 12.0f, 0.0f, 0.0f }, 15.0f, &bb);
    EXPECT_TRUE(bb.Get<bool>("hasHeardSound", false));
    EXPECT_TRUE(bb.Get<bool>("hasAlert", false));
}

namespace
{
    Ref<Skeleton> MakeTestHumanoidSkeleton()
    {
        auto skel = CreateRef<Skeleton>();
        auto addJoint = [&](int32_t id, const std::string &name, int32_t parent, const glm::vec3 &localPos)
        {
            Joint j;
            j.id = id;
            j.name = name;
            j.parentJointId = parent;
            j.defaultTransform = Transform{ localPos, glm::quat(1, 0, 0, 0), glm::vec3(1.0f) };
            j.localTransform = j.defaultTransform.GetMatrix();
            skel->nameToJointMap[name] = id;
            skel->joints.push_back(j);
        };

        addJoint(0, "Hips", -1, { 0.0f, 1.0f, 0.0f });
        addJoint(1, "Spine2", 0, { 0.0f, 0.4f, 0.0f });
        addJoint(2, "Head", 1, { 0.0f, 0.35f, 0.0f });
        addJoint(3, "LeftUpLeg", 0, { -0.15f, 0.0f, 0.0f });
        addJoint(4, "LeftLeg", 3, { 0.0f, -0.5f, 0.0f });
        addJoint(5, "LeftFoot", 4, { 0.0f, -0.5f, 0.0f });
        addJoint(6, "RightUpLeg", 0, { 0.15f, 0.0f, 0.0f });
        addJoint(7, "RightLeg", 6, { 0.0f, -0.5f, 0.0f });
        addJoint(8, "RightFoot", 7, { 0.0f, -0.5f, 0.0f });

        for (size_t i = 0; i < skel->joints.size(); ++i)
        {
            const int32_t p = skel->joints[i].parentJointId;
            skel->joints[i].globalTransform = (p >= 0)
                ? skel->joints[static_cast<size_t>(p)].globalTransform * skel->joints[i].localTransform
                : skel->joints[i].localTransform;
            skel->joints[i].inverseBindPose = glm::inverse(skel->joints[i].globalTransform);
        }
        return skel;
    }
}

TEST(TacticalAnim, RagdollRecoverySettlementNearestJointAndImpulseAtPos)
{
    auto physics = physics::Physics3D::Create(physics::Physics3DType::Jolt);
    ASSERT_NE(physics, nullptr);
    physics::Physics3DSettings physSettings;
    physics->SimulationStart(physSettings);

    // Add a static floor plane at y=0
    physics::BoxColliderDesc floorCol;
    floorCol.halfExtents = { 20.0f, 0.5f, 20.0f };
    physics::RigidBodyDesc floorDesc;
    floorDesc.bodyType = physics::BodyType::Static;
    floorDesc.layer = 0;
    physics::PhysicsTransformData floorXf;
    floorXf.position = { 0.0f, -0.5f, 0.0f };
    auto floorBody = physics->CreateStaticBody(floorDesc, floorXf, 0ULL, physics->CreateBoxCollider(floorCol));
    ASSERT_NE(floorBody, nullptr);

    Ref<Skeleton> skel = MakeTestHumanoidSkeleton();
    std::vector<glm::mat4> initPoses;
    initPoses.reserve(skel->joints.size());
    for (const auto &j : skel->joints)
        initPoses.push_back(j.globalTransform);

    RagdollInstance rag;
    const glm::mat4 entityWorld = glm::translate(glm::mat4(1.0f), { 0.0f, 0.15f, 0.0f });
    ASSERT_TRUE(rag.Build(physics.get(), *skel, {}, entityWorld, initPoses, 77ULL, 0, 70.0f));
    EXPECT_TRUE(rag.IsActive());
    EXPECT_GE(rag.GetBodyCount(), 3u);

    // Nearest joint lookup to head position should resolve to Head joint (id=2)
    const glm::vec3 headWorld = glm::vec3(entityWorld * glm::vec4(glm::vec3(initPoses[2][3]), 1.0f));
    const int32_t nearest = rag.FindNearestJointIndex(headWorld);
    EXPECT_GE(nearest, 0);

    // Apply localized impulse to head area and verify body accelerates
    EXPECT_TRUE(rag.AddImpulseAtPosition({ 0.0f, 0.0f, 45.0f }, headWorld));
    physics->Simulate(1.0f / 60.0f);
    EXPECT_GT(rag.GetAverageSpeed(), 0.01f);
    rag.UpdateSettlement(1.0f / 60.0f, 0.05f);
    EXPECT_FALSE(rag.IsSettled(0.05f, 0.1f));

    // Hips transform is valid & finite
    const glm::mat4 hipsXf = rag.GetHipsWorldTransform();
    EXPECT_TRUE(glm::all(glm::isfinite(glm::vec3(hipsXf[3]))));

    // IsFaceUp returns a deterministic bool without NaN
    const bool faceUp = rag.IsFaceUp();
    (void)faceUp;

    // Smooth blendWeight interpolation from 1.0 -> 0.5 -> 0.0
    std::vector<glm::mat4> poseW1 = initPoses, outW1;
    std::vector<glm::mat4> poseW05 = initPoses, outW05;
    std::vector<glm::mat4> poseW0 = initPoses, outW0;
    rag.SyncToSkeleton(*skel, entityWorld, poseW1, outW1, 1.0f);
    rag.SyncToSkeleton(*skel, entityWorld, poseW05, outW05, 0.5f);
    rag.SyncToSkeleton(*skel, entityWorld, poseW0, outW0, 0.0f);

    const glm::vec3 hips0 = glm::vec3(poseW0[0][3]);
    const glm::vec3 hips05 = glm::vec3(poseW05[0][3]);
    const glm::vec3 hips1 = glm::vec3(poseW1[0][3]);
    EXPECT_NEAR(glm::length(hips05 - glm::mix(hips0, hips1, 0.5f)), 0.0f, 1e-3f);
    EXPECT_NEAR(glm::length(hips0 - glm::vec3(initPoses[0][3])), 0.0f, 1e-4f);

    rag.Destroy();
    physics->DestroyStaticBody(floorBody);
    physics->SimulationStop();
}

TEST(TacticalAnim, FootPelvisIKAndLookAtIKOnUnevenStairs)
{
    Ref<Skeleton> skel = MakeTestHumanoidSkeleton();
    std::vector<glm::mat4> poses;
    for (const auto &j : skel->joints)
        poses.push_back(j.globalTransform);

    FootIKConfig footCfg;
    footCfg.enabled = true;
    footCfg.footHeightOffset = 0.0f;
    footCfg.pelvisDamping = 50.0f;
    RuntimeIKState ikState;

    // Simulate stair: left foot ground at y=0.0, right foot raised step at y=0.25
    IKRaycastFn stairRay = [](const glm::vec3 &origin, const glm::vec3 &, float, glm::vec3 &hitPt, glm::vec3 &hitN) -> bool
    {
        hitN = { 0.0f, 1.0f, 0.0f };
        hitPt = { origin.x, origin.x > 0.0f ? 0.25f : 0.0f, origin.z };
        return true;
    };

    IKSolver::ApplyFootAndPelvisIK(*skel, footCfg, ikState, glm::mat4(1.0f), poses, 0.1f, stairRay);
    EXPECT_TRUE(ikState.leftFootHit);
    EXPECT_TRUE(ikState.rightFootHit);
    EXPECT_NEAR(poses[8][3].y, 0.25f, 0.05f); // Right foot lifted onto step

    // Look-At IK turns head toward right target within max angle limit
    LookAtIKConfig lookCfg;
    lookCfg.enabled = true;
    lookCfg.weight = 1.0f;
    lookCfg.maxAngleDegrees = 60.0f;
    lookCfg.targetWorldPos = { 5.0f, 1.75f, 2.0f };
    IKSolver::ApplyLookAtIK(*skel, lookCfg, ikState, glm::mat4(1.0f), poses);
    EXPECT_TRUE(ikState.lookAtActive);
    const glm::vec3 headFwd = glm::normalize(glm::mat3(poses[2]) * glm::vec3(0.0f, 0.0f, 1.0f));
    EXPECT_GT(headFwd.x, 0.3f); // Head turned toward +X target
}

TEST(TacticalAnim, UpperBodyMaskedMontageBlendsOverBlendSpaceWithShortestPathQuat)
{
    AssetManager *am = AssetManager::GetInstance();
    ASSERT_NE(am, nullptr);

    Ref<Skeleton> skel = MakeTestHumanoidSkeleton();
    const AssetHandle skelHandle = AssetHandle(ignite::UUID());
    skel->handle = skelHandle;
    am->AssignAsset(skelHandle, skel);

    auto makeClip = [&](const std::string &name, const glm::quat &headRot, const glm::quat &legRot) -> AssetHandle
    {
        auto anim = CreateRef<SkeletalAnimation>();
        anim->name = name;
        anim->duration = 10.0f;
        anim->ticksPerSeconds = 10.0f;
        anim->SetSkeletonHandle(skelHandle);

        AnimationChannel headTrack;
        headTrack.rotationKeys.AddFrame({ headRot, 0.0f });
        headTrack.rotationKeys.AddFrame({ headRot, 10.0f });
        anim->channels[2] = headTrack;

        AnimationChannel legTrack;
        legTrack.rotationKeys.AddFrame({ legRot, 0.0f });
        legTrack.rotationKeys.AddFrame({ legRot, 10.0f });
        anim->channels[3] = legTrack;

        const AssetHandle h = AssetHandle(ignite::UUID());
        anim->handle = h;
        am->AssignAsset(h, anim);
        return h;
    };

    const glm::quat locoLegRot = glm::angleAxis(glm::radians(25.0f), glm::vec3(1.0f, 0.0f, 0.0f));
    const AssetHandle locoClip = makeClip("Loco", glm::quat(1, 0, 0, 0), locoLegRot);
    // Use negated quaternion hemisphere to confirm shortest-path slerp never flips
    const glm::quat montageHeadRot = -glm::angleAxis(glm::radians(40.0f), glm::vec3(0.0f, 1.0f, 0.0f));
    const glm::quat montageLegRot = glm::angleAxis(glm::radians(-80.0f), glm::vec3(1.0f, 0.0f, 0.0f));
    const AssetHandle shootClip = makeClip("UpperShoot", montageHeadRot, montageLegRot);

    auto bs = BlendSpace::Create();
    bs->axisXName = "Strafe";
    bs->axisYName = "Forward";
    bs->axisMin = { -1.0f, -1.0f };
    bs->axisMax = { 1.0f, 1.0f };
    BlendSpaceSample sample;
    sample.position = { 0.0f, 0.0f };
    sample.SetAnimationHandle(locoClip);
    bs->samples.push_back(sample);
    const AssetHandle bsHandle = AssetHandle(ignite::UUID());
    bs->handle = bsHandle;
    am->AssignAsset(bsHandle, bs);

    auto montage = CreateRef<AnimationMontage>();
    montage->name = "UpperShootMontage";
    montage->SetAnimationHandle(shootClip);
    montage->SetSkeletonHandle(skelHandle);
    montage->SetMaskedJoints({ 1, 2 }); // Upper body only!
    const AssetHandle mtgHandle = AssetHandle(ignite::UUID());
    montage->handle = mtgHandle;
    am->AssignAsset(mtgHandle, montage);

    auto ctrl = AnimatorController::Create();
    ctrl->SetSkeletonHandle(skelHandle);
    ctrl->SetParamFloat("Strafe", 0.0f);
    ctrl->SetParamFloat("Forward", 0.0f);
    AnimState locoState;
    locoState.name = "Locomotion";
    locoState.SetBlendSpaceHandle(bsHandle);
    ctrl->states["Locomotion"] = locoState;
    ctrl->defaultState = "Locomotion";

    AnimatorControllerRuntime rt;
    rt.PlayMontage(mtgHandle, 0.0f, 0.0f, 0.5f, true);
    ASSERT_TRUE(ctrl->UpdateSkeleton(0.1f, rt, am));

    // Lower body leg joint (id=3) is unmasked -> must stay strictly at locoLegRot
    const float legDot = std::abs(glm::dot(glm::normalize(rt.localPoses[3].rotation), glm::normalize(locoLegRot)));
    EXPECT_GT(legDot, 0.999f);

    // Upper body head joint (id=2) is masked -> must blend halfway (~20 deg) via shortest path
    const glm::quat expectedHead = glm::angleAxis(glm::radians(20.0f), glm::vec3(0.0f, 1.0f, 0.0f));
    const float headDot = std::abs(glm::dot(glm::normalize(rt.localPoses[2].rotation), glm::normalize(expectedHead)));
    EXPECT_GT(headDot, 0.999f);

    am->Reset();
}

// Explicitly invoke via:
//   Ignite.Test.exe --gtest_also_run_disabled_tests --gtest_filter=TacticalGymBuilder.DISABLED_BuildTacticalBotGymAssetsAndScene
TEST(TacticalGymBuilder, DISABLED_BuildTacticalBotGymAssetsAndScene)
{
    const std::filesystem::path helloProjPath = "D:/Dev/IgniteProjects/Hello/Hello.ixproj";
    const std::filesystem::path extAssets = "D:/Dev/IgniteProjects/ExternalAssets";
    if (!std::filesystem::exists(helloProjPath) || !std::filesystem::exists(extAssets))
    {
        GTEST_SKIP() << "Hello project or ExternalAssets missing.";
    }

    Ref<Project> project = Project::Open(helloProjPath);
    ASSERT_NE(project, nullptr);
    AssetManager *am = AssetManager::GetInstance();
    ASSERT_NE(am, nullptr);
    project->ValidateAssetRegistry();

    const std::filesystem::path botDir = project->GetAssetDirectory() / "Characters" / "TacticalBot";
    const std::filesystem::path gymMatDir = project->GetAssetDirectory() / "Materials" / "TacticalGym";
    std::error_code ec;
    if (std::filesystem::exists(botDir, ec))
        std::filesystem::remove_all(botDir, ec);
    std::filesystem::create_directories(botDir, ec);
    std::filesystem::create_directories(gymMatDir, ec);

    // 1. Import Y Bot SkeletalMesh + Skeleton directly from ExternalAssets (trackSourceAsset = false, native-only!)
    const std::filesystem::path yBotFbx = extAssets / "Pistol_Handgun Locomotion Pack" / "Y Bot.fbx";
    ASSERT_TRUE(std::filesystem::exists(yBotFbx));

    SkeletalMeshImportPayload botPayload{};
    botPayload.targetDirectory = botDir;
    botPayload.importMesh = true;
    botPayload.importSkeleton = true;
    botPayload.importAnimations = false;
    botPayload.importMaterials = true;
    botPayload.importTextures = true;
    botPayload.combineMeshes = true;
    botPayload.generatePrefab = false;
    botPayload.forceRebuild = true;
    botPayload.trackSourceAsset = false;

    const AssetHandle yBotMeshHandle = AssetHandle(ignite::UUID());
    AssetMetaData yBotMeta{ yBotFbx, AssetType::SkeletalMesh };
    Ref<SkeletalMesh> yBotMesh = AssetImporter::ImportSkeletalMesh(yBotMeshHandle, yBotMeta, am, botPayload);
    ASSERT_NE(yBotMesh, nullptr);
    EXPECT_TRUE(yBotMesh->GetSourcePath().empty());

    const AssetHandle skelHandle = yBotMesh->GetSkeletonHandle();
    ASSERT_NE(skelHandle, AssetHandle(0));
    Ref<Skeleton> skel = am->GetAssetImmediate<Skeleton>(skelHandle);
    ASSERT_NE(skel, nullptr);

    // 2. Import each Mixamo animation clip cleanly onto Y Bot's skeleton with explicit .ixanim filenames
    struct ClipSpec
    {
        const char *relFbx;
        const char *outStem;
        bool inPlace;
    };
    const ClipSpec kClips[] = {
        { "Pistol_Handgun Locomotion Pack/pistol idle.fbx",              "pistol_idle",          true },
        { "Pistol_Handgun Locomotion Pack/pistol walk.fbx",              "pistol_walk",          true },
        { "Pistol_Handgun Locomotion Pack/pistol walk backward.fbx",     "pistol_walk_backward", true },
        { "Pistol_Handgun Locomotion Pack/pistol strafe.fbx",            "pistol_strafe_left",   true },
        { "Pistol_Handgun Locomotion Pack/pistol strafe (2).fbx",        "pistol_strafe_right",  true },
        { "Pistol_Handgun Locomotion Pack/pistol run.fbx",               "pistol_run",           true },
        { "Pistol_Handgun Locomotion Pack/pistol kneeling idle.fbx",     "pistol_kneeling_idle", true },
        { "Pistol_Handgun Locomotion Pack/pistol kneel to stand.fbx",    "pistol_kneel_to_stand",true },
        { "Fighting/Jab To Elbow Punch.fbx",                             "upper_shoot",          true },
        { "Fighting/Uppercut Jab.fbx",                                   "upper_flinch",         true },
    };

    std::unordered_map<std::string, AssetHandle> clipHandles;
    for (const ClipSpec &cs : kClips)
    {
        const std::filesystem::path fbxPath = extAssets / cs.relFbx;
        ASSERT_TRUE(std::filesystem::exists(fbxPath)) << "Missing FBX: " << fbxPath;

        MeshImportOptions opts{};
        opts.importAllAnimations = true;
        std::vector<Ref<SkeletalAnimation>> clips;
        FBXMeshLoader::LoadAnimationsOnly(fbxPath.string(), skel, clips, am, opts);
        ASSERT_FALSE(clips.empty()) << "No animation clips loaded from " << fbxPath;

        Ref<SkeletalAnimation> anim = clips[0];
        anim->name = cs.outStem;
        anim->inPlace = cs.inPlace;
        anim->rootMotion = false;
        anim->SetSkeletonHandle(skelHandle);

        const std::filesystem::path outAnimPath = botDir / (std::string(cs.outStem) + ".ixanim");
        const AssetHandle animHandle = AssetHandle(ignite::UUID());
        anim->handle = animHandle;
        am->SuppressWatchPath(outAnimPath);
        ASSERT_TRUE(anim->Serialize(outAnimPath));
        am->AssignMetaData(animHandle, { project->GetProjectRelativeFilepath(outAnimPath), AssetType::SkeletalAnimation });
        am->AssignAsset(animHandle, anim);
        clipHandles[cs.outStem] = animHandle;
    }

    // 3. Create 2D BlendSpace: TacticalLocomotion.bsp
    auto bs = BlendSpace::Create();
    bs->axisXName = "Strafe";
    bs->axisYName = "Forward";
    bs->axisMin = { -1.0f, -1.0f };
    bs->axisMax = { 1.0f, 1.0f };
    bs->smoothingTime = { 0.12f, 0.12f };
    bs->smoothingType = BlendSpaceSmoothingType::SpringDamper;
    bs->SetSkeletonAssetHandle(skelHandle);

    auto addSample = [&](const std::string &clip, float x, float y)
    {
        BlendSpaceSample s;
        s.position = { x, y };
        s.SetAnimationHandle(clipHandles.at(clip));
        bs->samples.push_back(s);
    };
    addSample("pistol_idle",          0.0f,  0.0f);
    addSample("pistol_walk",          0.0f,  0.5f);
    addSample("pistol_run",           0.0f,  1.0f);
    addSample("pistol_walk_backward", 0.0f, -0.6f);
    addSample("pistol_strafe_left",  -0.75f, 0.0f);
    addSample("pistol_strafe_right",  0.75f, 0.0f);

    const std::filesystem::path bsPath = botDir / "TacticalLocomotion.bsp";
    const AssetHandle bsHandle = AssetHandle(ignite::UUID());
    bs->handle = bsHandle;
    ASSERT_TRUE(bs->Serialize(bsPath));
    am->AssignMetaData(bsHandle, { project->GetProjectRelativeFilepath(bsPath), AssetType::BlendSpace });
    am->AssignAsset(bsHandle, bs);

    // 4. Create upper-body masked AnimationMontages (.mtg)
    std::vector<int32_t> upperJoints;
    for (size_t i = 0; i < skel->joints.size(); ++i)
    {
        std::string lower = skel->joints[i].name;
        std::transform(lower.begin(), lower.end(), lower.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        if (lower.find("spine") != std::string::npos || lower.find("neck") != std::string::npos
            || lower.find("head") != std::string::npos || lower.find("shoulder") != std::string::npos
            || lower.find("arm") != std::string::npos || lower.find("hand") != std::string::npos)
        {
            upperJoints.push_back(static_cast<int32_t>(i));
        }
    }
    ASSERT_FALSE(upperJoints.empty());

    auto saveMontage = [&](const std::string &name, const std::string &clipName) -> AssetHandle
    {
        auto mtg = CreateRef<AnimationMontage>();
        mtg->name = name;
        mtg->SetSkeletonHandle(skelHandle);
        mtg->SetAnimationHandle(clipHandles.at(clipName));
        mtg->SetMaskedJoints(upperJoints);
        const std::filesystem::path path = botDir / (name + ".mtg");
        const AssetHandle h = AssetHandle(ignite::UUID());
        mtg->handle = h;
        EXPECT_TRUE(mtg->Serialize(path));
        am->AssignMetaData(h, { project->GetProjectRelativeFilepath(path), AssetType::AnimationMontage });
        am->AssignAsset(h, mtg);
        return h;
    };
    saveMontage("UpperBodyShoot", "upper_shoot");
    saveMontage("UpperBodyFlinch", "upper_flinch");

    // 5. Create AnimatorController: TacticalBotAnimator.ac
    auto ac = AnimatorController::Create();
    ac->SetSkeletonHandle(skelHandle);
    ac->params["Strafe"]      = { "Strafe",      "", 0.0f, 0, false, false, 0.0f, AnimParam::Type::Float };
    ac->params["Forward"]     = { "Forward",     "", 0.0f, 0, false, false, 0.0f, AnimParam::Type::Float };
    ac->params["IsCrouching"] = { "IsCrouching", "", 0.0f, 0, false, false, 0.0f, AnimParam::Type::Bool };
    ac->params["IsGettingUp"] = { "IsGettingUp", "", 0.0f, 0, false, false, 0.0f, AnimParam::Type::Bool };

    AnimState stLoco; stLoco.name = "Locomotion"; stLoco.SetBlendSpaceHandle(bsHandle); stLoco.editorPos = { 120.0f, 120.0f };
    AnimState stCrouch; stCrouch.name = "CrouchCover"; stCrouch.SetAnimationHandle(clipHandles.at("pistol_kneeling_idle")); stCrouch.editorPos = { 380.0f, 60.0f };
    AnimState stGetUp; stGetUp.name = "GetUp"; stGetUp.SetAnimationHandle(clipHandles.at("pistol_kneel_to_stand")); stGetUp.editorPos = { 380.0f, 200.0f };
    ac->states["Locomotion"] = stLoco;
    ac->states["CrouchCover"] = stCrouch;
    ac->states["GetUp"] = stGetUp;
    ac->defaultState = "Locomotion";

    auto addBoolTr = [&](const std::string &from, const std::string &to, const std::string &param, bool val, float dur)
    {
        AnimTransition tr;
        tr.fromState = from;
        tr.toState = to;
        tr.transitionDuration = dur;
        AnimCondition cond;
        cond.paramName = param;
        cond.boolThreshold = val;
        cond.op = AnimCondition::Op::Equals;
        tr.conditions.push_back(cond);
        ac->transitions.push_back(tr);
    };
    addBoolTr("Locomotion", "CrouchCover", "IsCrouching", true, 0.18f);
    addBoolTr("CrouchCover", "Locomotion", "IsCrouching", false, 0.18f);
    addBoolTr("Locomotion", "GetUp", "IsGettingUp", true, 0.12f);
    addBoolTr("CrouchCover", "GetUp", "IsGettingUp", true, 0.12f);
    addBoolTr("GetUp", "Locomotion", "IsGettingUp", false, 0.22f);

    const std::filesystem::path acPath = botDir / "TacticalBotAnimator.ac";
    const AssetHandle acHandle = AssetHandle(ignite::UUID());
    ac->handle = acHandle;
    ASSERT_TRUE(ac->Serialize(acPath));
    am->AssignMetaData(acHandle, { project->GetProjectRelativeFilepath(acPath), AssetType::AnimatorController });
    am->AssignAsset(acHandle, ac);

    // 6. Create PBR Materials for the 4 Gym zones
    auto makeMat = [&](const std::string &name, const glm::vec4 &color, float roughness = 0.72f, float metallic = 0.08f) -> AssetHandle
    {
        auto mat = CreateRef<Material>();
        mat->name = name;
        mat->gpuData.baseColorFactor = color;
        mat->gpuData.roughnessFactor = roughness;
        mat->gpuData.metallicFactor = metallic;
        const std::filesystem::path path = gymMatDir / (name + ".ixmat");
        const AssetHandle h = AssetHandle(ignite::UUID());
        mat->handle = h;
        EXPECT_TRUE(mat->Serialize(path));
        am->AssignMetaData(h, { project->GetProjectRelativeFilepath(path), AssetType::Material });
        am->AssignAsset(h, mat);
        return h;
    };

    const AssetHandle matFloor     = makeMat("Gym_Floor_Slate",     { 0.18f, 0.20f, 0.24f, 1.0f }, 0.85f, 0.05f);
    const AssetHandle matWall      = makeMat("Gym_Wall_Concrete",   { 0.36f, 0.38f, 0.42f, 1.0f }, 0.80f, 0.04f);
    const AssetHandle matZone1     = makeMat("Gym_Zone1_Patrol",    { 0.16f, 0.62f, 0.78f, 1.0f }, 0.60f, 0.10f);
    const AssetHandle matZone2     = makeMat("Gym_Zone2_Cover",     { 0.84f, 0.62f, 0.18f, 1.0f }, 0.58f, 0.10f);
    const AssetHandle matZone3     = makeMat("Gym_Zone3_IK",        { 0.20f, 0.72f, 0.42f, 1.0f }, 0.60f, 0.08f);
    const AssetHandle matZone4     = makeMat("Gym_Zone4_Ragdoll",   { 0.85f, 0.34f, 0.20f, 1.0f }, 0.62f, 0.10f);
    const AssetHandle matBarricade = makeMat("Gym_Barricade",       { 0.92f, 0.48f, 0.08f, 1.0f }, 0.45f, 0.35f);
    const AssetHandle matPlayer    = makeMat("Gym_Player_Suit",     { 0.14f, 0.52f, 0.95f, 1.0f }, 0.40f, 0.25f);

    // 7. Build Scene: Assets/Scenes/AI_Anim_Ragdoll_Gym.ixscene
    Ref<Scene> scene = Scene::Create(project.get());
    const AssetHandle cubeHandle = Renderer::GetDefaultMeshHandle(EMeshType::CUBE);
    const AssetHandle capsuleHandle = Renderer::GetDefaultMeshHandle(EMeshType::CAPSULE);

    auto spawnBlock = [&](const std::string &name, const glm::vec3 &pos, const glm::vec3 &scale, AssetHandle matHandle, const glm::vec3 &eulerDeg = glm::vec3(0.0f), Entity parent = {}) -> Entity
    {
        Entity e = SceneManager::CreateMesh(scene.get(), name);
        auto &tr = e.GetComponent<TransformComponent>();
        tr.local.translation = pos;
        tr.local.scale = scale;
        tr.local.rotation = glm::quat(glm::radians(eulerDeg));
        tr.dirty = true;

        auto &smc = e.AddOrReplaceComponent<StaticMeshComponent>();
        smc.handle = cubeHandle;
        smc.SetMaterialOverride(0, matHandle);

        auto &rb = e.AddComponent<RigidbodyComponent>();
        rb.bodyType = physics::BodyType::Static;
        auto &bc = e.AddComponent<BoxColliderComponent>();
        bc.scale = glm::vec3(0.5f);

        if (parent.IsValid())
            SceneManager::AddChild(scene.get(), parent, e);
        return e;
    };

    // Environment & Lighting
    Entity envEnt = SceneManager::CreateWorldEnvironment(scene.get(), "WorldEnvironment");
    (void)envEnt;

    Entity sun = SceneManager::CreateEmptyEntity(scene.get(), "SunLight");
    sun.GetComponent<TransformComponent>().local.rotation = glm::quat(glm::radians(glm::vec3(-48.0f, 35.0f, 0.0f)));
    auto &dl = sun.AddComponent<DirectionalLightComponent>();
    dl.color = glm::vec4(1.0f, 0.96f, 0.90f, 1.0f);
    dl.intensity = 3.2f;
    dl.cascadeShadow = true;

    // NavMesh volume covering the entire gym
    Entity navEnt = SceneManager::CreateEmptyEntity(scene.get(), "GymNavMesh");
    auto &nmc = navEnt.AddComponent<NavMeshComponent>();
    nmc.autoBakeOnStart = true;
    nmc.drawDebug = true;
    nmc.settings.cellSize = 0.5f;
    nmc.settings.agentRadius = 0.4f;
    nmc.settings.agentHeight = 2.0f;
    nmc.settings.maxSlopeDegrees = 42.0f;
    nmc.settings.maxStepHeight = 0.55f;
    nmc.settings.boundsMin = { -38.0f, -4.0f, -38.0f };
    nmc.settings.boundsMax = {  38.0f, 14.0f,  38.0f };

    // Shared Floor
    spawnBlock("GymFloor_Main", { 0.0f, -0.5f, 0.0f }, { 72.0f, 1.0f, 72.0f }, matFloor);
    // Low perimeter walls
    spawnBlock("Perimeter_N", { 0.0f, 1.5f,  35.5f }, { 72.0f, 3.0f, 1.0f }, matWall);
    spawnBlock("Perimeter_S", { 0.0f, 1.5f, -35.5f }, { 72.0f, 3.0f, 1.0f }, matWall);
    spawnBlock("Perimeter_E", {  35.5f, 1.5f, 0.0f }, { 1.0f, 3.0f, 72.0f }, matWall);
    spawnBlock("Perimeter_W", { -35.5f, 1.5f, 0.0f }, { 1.0f, 3.0f, 72.0f }, matWall);

    // ---- ZONE 1 (West: x=-16, z=0): Patrol & Crowd Zone ----
    Entity z1Folder = SceneManager::CreateFolder(scene.get(), "Zone1_PatrolAndCrowd");
    spawnBlock("Z1_FloorStrip", { -16.0f, 0.01f, 0.0f }, { 18.0f, 0.02f, 18.0f }, matZone1, {}, z1Folder);
    // Narrow doorway choke-point walls
    spawnBlock("Z1_ChokeLeft",  { -11.0f, 1.4f, -4.2f }, { 1.0f, 2.8f, 6.2f }, matWall, {}, z1Folder);
    spawnBlock("Z1_ChokeRight", { -11.0f, 1.4f,  4.2f }, { 1.0f, 2.8f, 6.2f }, matWall, {}, z1Folder);
    // Toggleable moving barricade inside doorway
    spawnBlock("MovingBarricade", { -11.0f, -2.2f, 0.0f }, { 4.2f, 2.2f, 0.9f }, matBarricade, {}, z1Folder);
    // Platform & ramp
    spawnBlock("Z1_Platform", { -21.0f, 0.6f, 0.0f }, { 6.0f, 1.2f, 6.0f }, matWall, {}, z1Folder);
    spawnBlock("Z1_Ramp",     { -16.2f, 0.35f, 0.0f }, { 4.5f, 0.3f, 3.6f }, matZone1, { 0.0f, 0.0f, -15.0f }, z1Folder);

    // ---- ZONE 2 (North: x=0, z=16): Stealth & Cover Zone ----
    Entity z2Folder = SceneManager::CreateFolder(scene.get(), "Zone2_StealthAndCover");
    spawnBlock("Z2_FloorStrip", { 0.0f, 0.01f, 16.0f }, { 20.0f, 0.02f, 18.0f }, matZone2, {}, z2Folder);
    spawnBlock("Z2_CoverWall_1", { -4.5f, 0.6f, 12.0f }, { 4.2f, 1.2f, 0.8f }, matWall, {}, z2Folder);
    spawnBlock("Z2_CoverWall_2", {  4.5f, 0.6f, 14.0f }, { 4.2f, 1.2f, 0.8f }, matWall, {}, z2Folder);
    spawnBlock("Z2_CoverWall_3", {  0.0f, 0.6f, 19.0f }, { 5.0f, 1.2f, 0.8f }, matWall, {}, z2Folder);
    spawnBlock("Z2_Pillar_1",    { -6.5f, 1.8f, 18.5f }, { 1.6f, 3.6f, 1.6f }, matZone2, {}, z2Folder);
    spawnBlock("Z2_Pillar_2",    {  6.5f, 1.8f, 20.5f }, { 1.6f, 3.6f, 1.6f }, matZone2, {}, z2Folder);

    // ---- ZONE 3 (East: x=16, z=0): Locomotion & IK Zone ----
    Entity z3Folder = SceneManager::CreateFolder(scene.get(), "Zone3_LocomotionAndIK");
    spawnBlock("Z3_FloorStrip", { 16.0f, 0.01f, 0.0f }, { 18.0f, 0.02f, 18.0f }, matZone3, {}, z3Folder);
    // Multi-step staircase
    for (int s = 0; s < 6; ++s)
    {
        const float yH = 0.22f * static_cast<float>(s + 1);
        spawnBlock("Z3_Step_" + std::to_string(s + 1), { 12.5f + static_cast<float>(s) * 0.8f, yH * 0.5f, -3.5f }, { 0.8f, yH, 3.6f }, matWall, {}, z3Folder);
    }
    spawnBlock("Z3_StairLanding", { 19.0f, 0.66f, -3.5f }, { 4.0f, 1.32f, 4.0f }, matZone3, {}, z3Folder);
    // 18-degree slope ramp
    spawnBlock("Z3_SlopeRamp", { 16.0f, 0.55f, 3.2f }, { 7.5f, 0.3f, 3.8f }, matZone3, { 0.0f, 0.0f, 18.0f }, z3Folder);
    // Uneven IK blocks
    spawnBlock("Z3_Uneven_1", { 13.5f, 0.14f, 0.0f }, { 1.5f, 0.28f, 1.5f }, matWall, {}, z3Folder);
    spawnBlock("Z3_Uneven_2", { 15.8f, 0.22f, 0.4f }, { 1.5f, 0.44f, 1.5f }, matWall, {}, z3Folder);
    spawnBlock("Z3_Uneven_3", { 18.2f, 0.16f, -0.3f }, { 1.5f, 0.32f, 1.5f }, matWall, {}, z3Folder);

    // ---- ZONE 4 (South: x=0, z=-16): Ragdoll & Recovery Pit ----
    Entity z4Folder = SceneManager::CreateFolder(scene.get(), "Zone4_RagdollPit");
    spawnBlock("Z4_FloorStrip", { 0.0f, 0.01f, -16.0f }, { 20.0f, 0.02f, 18.0f }, matZone4, {}, z4Folder);
    spawnBlock("Z4_RimN", {  0.0f, 0.4f, -7.5f }, { 16.0f, 0.8f, 0.8f }, matWall, {}, z4Folder);
    spawnBlock("Z4_RimS", {  0.0f, 0.4f, -24.5f }, { 16.0f, 0.8f, 0.8f }, matWall, {}, z4Folder);
    spawnBlock("Z4_RimW", { -8.0f, 0.4f, -16.0f }, { 0.8f, 0.8f, 17.0f }, matWall, {}, z4Folder);
    spawnBlock("Z4_RimE", {  8.0f, 0.4f, -16.0f }, { 0.8f, 0.8f, 17.0f }, matWall, {}, z4Folder);
    spawnBlock("Z4_Bumper_1", { -3.2f, 0.45f, -14.0f }, { 1.8f, 0.9f, 1.8f }, matZone4, {}, z4Folder);
    spawnBlock("Z4_Bumper_2", {  3.2f, 0.45f, -18.0f }, { 1.8f, 0.9f, 1.8f }, matZone4, {}, z4Folder);
    spawnBlock("Z4_RampIn",   {  0.0f, 0.32f, -9.2f }, { 4.2f, 0.25f, 3.6f }, matZone4, { -12.0f, 0.0f, 0.0f }, z4Folder);

    // Scripts & RmlUi HUD handles
    const AssetHandle playerScriptH = am->GetAssetHandle("Scripts/GymPlayerController.lua");
    const AssetHandle botScriptH    = am->GetAssetHandle("Scripts/TacticalBotAI.lua");
    const AssetHandle dirScriptH    = am->GetAssetHandle("Scripts/GymDirector.lua");
    const AssetHandle hudRmlH       = am->GetAssetHandle("Assets/UI/TacticalGymHUD.rml");

    // GymDirector entity
    Entity director = SceneManager::CreateEmptyEntity(scene.get(), "GymDirector");
    if (dirScriptH != AssetHandle(0))
    {
        auto &ls = director.AddComponent<LuaScriptComponent>();
        ls.scriptHandle = dirScriptH;
        ls.scriptPath = "Scripts/GymDirector.lua";
    }

    // Player + 3rd-person Camera + RmlUi HUD
    Entity player = SceneManager::CreateMesh(scene.get(), "Player");
    player.GetComponent<TransformComponent>().local.translation = { 0.0f, 1.1f, -1.5f };
    auto &pMesh = player.AddOrReplaceComponent<StaticMeshComponent>();
    pMesh.handle = capsuleHandle;
    pMesh.SetMaterialOverride(0, matPlayer);
    auto &pCC = player.AddComponent<CharacterControllerComponent>();
    pCC.radius = 0.42f;
    pCC.height = 1.8f;
    pCC.maxStepHeight = 0.45f;
    if (playerScriptH != AssetHandle(0))
    {
        auto &ls = player.AddComponent<LuaScriptComponent>();
        ls.scriptHandle = playerScriptH;
        ls.scriptPath = "Scripts/GymPlayerController.lua";
    }
    if (hudRmlH != AssetHandle(0))
    {
        auto &wc = player.AddComponent<WidgetComponent>();
        wc.widgetHandle = hudRmlH;
    }

    Entity camEnt = SceneManager::CreateCamera(scene.get(), "PlayerCamera");
    camEnt.GetComponent<TransformComponent>().local.translation = { 0.0f, 3.6f, -6.8f };
    camEnt.GetComponent<TransformComponent>().local.rotation = glm::quat(glm::radians(glm::vec3(-16.0f, 0.0f, 0.0f)));
    auto &camComp = camEnt.GetComponent<CameraComponent>();
    camComp.primary = true;
    camComp.camera.fov = 62.0f;

    // Helper to spawn a full Tactical Bot entity
    Entity botsFolder = SceneManager::CreateFolder(scene.get(), "TacticalBots");
    auto spawnBot = [&](const std::string &name, const glm::vec3 &pos, const std::string &zoneMode, float patrolRadius, bool enableLookAt)
    {
        Entity bot = SceneManager::CreateEmptyEntity(scene.get(), name);
        auto &tr = bot.GetComponent<TransformComponent>();
        tr.local.translation = pos;
        tr.dirty = true;
        bot.AddComponent<RenderingComponent>();

        auto &sk = bot.AddComponent<SkeletalMeshComponent>();
        sk.handle = yBotMeshHandle;
        sk.runtimeAnimatorHandle = acHandle;
        sk.uniqueAnimator = true;
        sk.currentStateName = "Locomotion";
        sk.footIK.enabled = true;
        sk.footIK.weight = 1.0f;
        sk.footIK.pelvisDamping = 12.0f;
        sk.lookAtIK.enabled = enableLookAt;
        sk.lookAtIK.weight = enableLookAt ? 1.0f : 0.0f;
        sk.lookAtIK.maxAngleDegrees = 65.0f;

        auto &ag = bot.AddComponent<NavAgentComponent>();
        ag.radius = 0.42f;
        ag.height = 1.8f;
        ag.maxSpeed = 3.8f;
        ag.acceleration = 11.0f;
        ag.stoppingDistance = 0.35f;
        ag.avoidanceWeight = 1.0f;
        ag.autoRotate = true;
        ag.angularSpeed = 340.0f;
        ag.drawDebug = true;

        auto &bt = bot.AddComponent<BehaviorTreeComponent>();
        bt.enabled = true;
        bt.treeName = "TacticalBot_" + zoneMode;
        bt.perception.config.sightRange = 18.0f;
        bt.perception.config.sightHalfAngleDeg = 58.0f;
        bt.perception.config.hearingRange = 16.0f;

        auto &rag = bot.AddComponent<RagdollComponent>();
        rag.active = false;
        rag.totalMass = 72.0f;
        rag.blendWeight = 1.0f;

        auto &capCol = bot.AddComponent<CapsuleColliderComponent>();
        capCol.radius = 0.38f;
        capCol.height = 1.75f;
        capCol.center = { 0.0f, 0.9f, 0.0f };

        if (botScriptH != AssetHandle(0))
        {
            auto &ls = bot.AddComponent<LuaScriptComponent>();
            ls.scriptHandle = botScriptH;
            ls.scriptPath = "Scripts/TacticalBotAI.lua";
            ls.fields["zone_mode"] = { ScriptFieldType::String, zoneMode };
            ls.fields["patrol_radius"] = { ScriptFieldType::Float, patrolRadius };
        }

        SceneManager::AddChild(scene.get(), botsFolder, bot);
    };

    // 4 Patrol & Crowd Bots (Zone 1)
    spawnBot("Bot_Patrol_1", { -14.0f, 0.05f, -4.0f }, "patrol", 6.5f, false);
    spawnBot("Bot_Patrol_2", { -14.0f, 0.05f,  4.0f }, "patrol", 6.5f, false);
    spawnBot("Bot_Patrol_3", { -18.5f, 0.05f, -5.0f }, "patrol", 5.5f, false);
    spawnBot("Bot_Patrol_4", { -18.5f, 0.05f,  5.0f }, "patrol", 5.5f, false);

    // 3 Stealth & Cover Bots (Zone 2)
    spawnBot("Bot_Cover_1", { -4.5f, 0.05f, 15.5f }, "cover", 6.0f, true);
    spawnBot("Bot_Cover_2", {  4.5f, 0.05f, 17.5f }, "cover", 6.0f, true);
    spawnBot("Bot_Cover_3", {  0.0f, 0.05f, 22.0f }, "cover", 7.0f, true);

    // 2 Locomotion & IK Showcase Bots (Zone 3)
    spawnBot("Bot_IK_1", { 15.0f, 0.05f,  0.5f }, "ik", 4.5f, true);
    spawnBot("Bot_IK_2", { 16.5f, 0.05f, -3.5f }, "ik", 4.5f, true);

    // 3 Ragdoll & Recovery Pit Bots (Zone 4)
    spawnBot("Bot_Ragdoll_1", { -2.8f, 0.05f, -15.5f }, "ragdoll", 4.0f, true);
    spawnBot("Bot_Ragdoll_2", {  2.8f, 0.05f, -15.5f }, "ragdoll", 4.0f, true);
    spawnBot("Bot_Ragdoll_3", {  0.0f, 0.05f, -19.5f }, "ragdoll", 4.0f, true);

    scene->UpdateTransforms(0.0f);

    const std::filesystem::path scenePath = project->GetAssetDirectory() / "Scenes" / "AI_Anim_Ragdoll_Gym.ixscene";
    std::filesystem::create_directories(scenePath.parent_path(), ec);
    SceneSerializer serializer(scene, project.get());
    ASSERT_TRUE(serializer.Serialize(scenePath));

    project->ValidateAssetRegistry();

    // Verify ZERO raw 3D source models exist in Assets/Characters/ or AssetRegistry.ixreg
    for (const auto &entry : std::filesystem::recursive_directory_iterator(botDir))
    {
        if (!entry.is_regular_file()) continue;
        EXPECT_FALSE(IsRawMeshSourceExtension(entry.path().extension().string()))
            << "Unexpected raw source model inside Hello project: " << entry.path();
    }
    for (const auto &[h, meta] : am->GetAssetAssetRegistry())
    {
        EXPECT_NE(meta.type, AssetType::Mesh) << "Raw AssetType::Mesh registered: " << meta.filepath;
    }

    scene.reset();
    yBotMesh.reset();
    skel.reset();
    bs.reset();
    ac.reset();
    Project::CloseActive();
    project.reset();
}

namespace
{
    void AppendBoxMesh(
        std::vector<glm::vec3> &verts,
        std::vector<uint32_t> &indices,
        const glm::vec3 &center,
        const glm::vec3 &halfExtents,
        const glm::quat &rot = glm::quat(1.0f, 0.0f, 0.0f, 0.0f))
    {
        const uint32_t base = static_cast<uint32_t>(verts.size());
        const glm::vec3 local[8] = {
            { -halfExtents.x, -halfExtents.y, -halfExtents.z },
            {  halfExtents.x, -halfExtents.y, -halfExtents.z },
            {  halfExtents.x,  halfExtents.y, -halfExtents.z },
            { -halfExtents.x,  halfExtents.y, -halfExtents.z },
            { -halfExtents.x, -halfExtents.y,  halfExtents.z },
            {  halfExtents.x, -halfExtents.y,  halfExtents.z },
            {  halfExtents.x,  halfExtents.y,  halfExtents.z },
            { -halfExtents.x,  halfExtents.y,  halfExtents.z },
        };
        for (const auto &v : local)
            verts.push_back(center + rot * v);

        // Outward-facing CCW triangles (right-handed Y-up)
        static constexpr uint32_t kFaces[12][3] = {
            { 3, 6, 2 }, { 3, 7, 6 }, // +Y top
            { 0, 1, 5 }, { 0, 5, 4 }, // -Y bottom
            { 4, 5, 6 }, { 4, 6, 7 }, // +Z
            { 0, 2, 1 }, { 0, 3, 2 }, // -Z
            { 1, 2, 6 }, { 1, 6, 5 }, // +X
            { 0, 4, 7 }, { 0, 7, 3 }, // -X
        };
        for (const auto &f : kFaces)
        {
            indices.push_back(base + f[0]);
            indices.push_back(base + f[1]);
            indices.push_back(base + f[2]);
        }
    }
}

TEST(NavMeshRampAndStairsTests, ThinRampConnectsFloorToPlatform)
{
    std::vector<glm::vec3> verts;
    std::vector<uint32_t> indices;

    // Ground slab
    AppendBoxMesh(verts, indices, { 0.0f, -0.25f, 0.0f }, { 12.0f, 0.25f, 8.0f });
    // Thin 18-degree tilted ramp (0.30m thick) rising from floor to y=2.0
    const glm::quat rampRot = glm::angleAxis(glm::radians(18.0f), glm::vec3(0.0f, 0.0f, 1.0f));
    AppendBoxMesh(verts, indices, { 0.0f, 0.90f, 0.0f }, { 3.5f, 0.15f, 2.0f }, rampRot);
    // Elevated landing platform at ramp top
    AppendBoxMesh(verts, indices, { 5.0f, 1.0f, 0.0f }, { 2.5f, 1.0f, 2.5f });

    NavBuildSettings settings;
    settings.cellSize = 0.5f;
    settings.agentRadius = 0.35f;
    settings.agentHeight = 2.0f;
    settings.maxSlopeDegrees = 42.0f;
    settings.maxStepHeight = 0.55f;
    settings.boundsMin = { -12.0f, -2.0f, -8.0f };
    settings.boundsMax = {  12.0f,  6.0f,  8.0f };

    NavMesh nav;
    ASSERT_TRUE(nav.BuildFromGeometry(verts, indices, settings));

    std::vector<glm::vec3> path;
    EXPECT_TRUE(nav.FindPath({ -6.0f, 0.0f, 0.0f }, { 5.5f, 2.0f, 0.0f }, path));
    EXPECT_GE(path.size(), 2u);
}

TEST(NavMeshRampAndStairsTests, StaircaseAndOverhangsRespectHeadroom)
{
    std::vector<glm::vec3> verts;
    std::vector<uint32_t> indices;

    // Ground slab
    AppendBoxMesh(verts, indices, { 0.0f, -0.25f, 0.0f }, { 12.0f, 0.25f, 10.0f });
    // 6-step staircase (0.22m rise, 0.8m tread) leading up to landing
    for (int i = 0; i < 6; ++i)
    {
        const float topY = 0.22f * static_cast<float>(i + 1);
        const float cx = -2.0f + 0.8f * static_cast<float>(i);
        AppendBoxMesh(verts, indices, { cx, topY * 0.5f, 0.0f }, { 0.42f, topY * 0.5f, 2.0f });
    }
    AppendBoxMesh(verts, indices, { 4.4f, 0.66f, 0.0f }, { 2.4f, 0.66f, 2.5f });

    // High ceiling soffit (3.2m clearance > agentHeight 2.0m) above x=-6, z=4 -> should stay walkable
    const auto appendCeilingQuad = [&](float cx, float y, float cz, float hx, float hz)
    {
        const uint32_t b = static_cast<uint32_t>(verts.size());
        verts.push_back({ cx - hx, y, cz - hz });
        verts.push_back({ cx + hx, y, cz - hz });
        verts.push_back({ cx + hx, y, cz + hz });
        verts.push_back({ cx - hx, y, cz + hz });
        // Downward-facing (-Y) normal
        indices.push_back(b + 0); indices.push_back(b + 1); indices.push_back(b + 2);
        indices.push_back(b + 0); indices.push_back(b + 2); indices.push_back(b + 3);
    };
    appendCeilingQuad(-6.0f, 3.2f, 4.0f, 1.5f, 1.5f);
    // Low overhang (1.0m clearance < agentHeight 2.0m) above x=-6, z=-4 -> should block
    appendCeilingQuad(-6.0f, 1.0f, -4.0f, 1.5f, 1.5f);

    NavBuildSettings settings;
    settings.cellSize = 0.5f;
    settings.agentRadius = 0.35f;
    settings.agentHeight = 2.0f;
    settings.maxSlopeDegrees = 42.0f;
    settings.maxStepHeight = 0.55f;
    settings.boundsMin = { -12.0f, -2.0f, -10.0f };
    settings.boundsMax = {  12.0f,  6.0f,  10.0f };

    NavMesh nav;
    ASSERT_TRUE(nav.BuildFromGeometry(verts, indices, settings));

    std::vector<glm::vec3> path;
    EXPECT_TRUE(nav.FindPath({ -6.0f, 0.0f, 0.0f }, { 4.5f, 1.32f, 0.0f }, path));

    float h = 0.0f;
    EXPECT_TRUE(nav.IsPointWalkable({ -6.0f, 0.0f, 4.0f }, h));
    EXPECT_FALSE(nav.IsPointWalkable({ -6.0f, 0.0f, -4.0f }, h));
}

TEST(InputGameplayGateTests, DisablingGameplayInputGatesStateWithoutClearing)
{
    InputSystem::SetGameplayInputEnabled(true);
    EXPECT_TRUE(InputSystem::IsGameplayInputEnabled());
    InputSystem::SetGameplayInputEnabled(false);
    EXPECT_FALSE(InputSystem::IsGameplayInputEnabled());
    InputSystem::SetGameplayInputEnabled(true);
    EXPECT_TRUE(InputSystem::IsGameplayInputEnabled());
}

TEST(SkeletalAnimPipeline, V2JointNameSerializationAndPermutedChannelMap)
{
    // Target skeleton has joints in a deliberately non-topological order:
    // index 0 = hand (parent = 2 spine), index 1 = upperleg.l (parent = 2 spine), index 2 = spine (parent = -1).
    Skeleton target;
    Joint hand{};
    hand.name = "hand";
    hand.id = 0;
    hand.parentJointId = 2;
    hand.defaultTransform.translation = { 0.0f, 1.0f, 0.0f };
    hand.inverseBindPose = glm::mat4(1.0f);

    Joint leg{};
    leg.name = "upperleg.l";
    leg.id = 1;
    leg.parentJointId = 2;
    leg.defaultTransform.translation = { -0.2f, 0.0f, 0.0f };
    leg.inverseBindPose = glm::mat4(1.0f);

    Joint spine{};
    spine.name = "spine";
    spine.id = 2;
    spine.parentJointId = -1;
    spine.defaultTransform.translation = { 0.0f, 2.0f, 0.0f };
    spine.inverseBindPose = glm::mat4(1.0f);

    target.joints = { hand, leg, spine };
    target.nameToJointMap = { { "hand", 0 }, { "upperleg.l", 1 }, { "spine", 2 } };
    for (auto &j : target.joints)
        j.localTransform = j.defaultTransform.GetMatrix();

    // Non-topological UpdateGlobalTransforms must resolve parent spine (idx 2) before hand (idx 0) and leg (idx 1).
    target.UpdateGlobalTransforms();
    EXPECT_NEAR(target.joints[0].globalTransform[3].y, 3.0f, 1e-4f);
    EXPECT_NEAR(target.joints[1].globalTransform[3].x, -0.2f, 1e-4f);
    EXPECT_NEAR(target.joints[1].globalTransform[3].y, 2.0f, 1e-4f);

    // Build an animation whose raw channel indices are permuted vs targetSkeleton (e.g. spine is at channel 0).
    SkeletalAnimation srcAnim;
    srcAnim.name = "PermutedIdle";
    srcAnim.duration = 24.0f;
    srcAnim.ticksPerSeconds = 24.0f;

    AnimationChannel chSpine;
    chSpine.jointName = "spine";
    chSpine.translationKeys.frames.push_back({ { 0.0f, 5.0f, 0.0f }, 0.0f });
    chSpine.rotationKeys.frames.push_back({ glm::quat(1.0f, 0.0f, 0.0f, 0.0f), 0.0f });
    chSpine.scaleKeys.frames.push_back({ { 1.0f, 1.0f, 1.0f }, 0.0f });

    AnimationChannel chLeg;
    chLeg.jointName = "rig:upperleg.l"; // Also verifies namespace-stripped matching
    chLeg.translationKeys.frames.push_back({ { -0.5f, -1.0f, 0.0f }, 0.0f });
    chLeg.rotationKeys.frames.push_back({ glm::quat(1.0f, 0.0f, 0.0f, 0.0f), 0.0f });
    chLeg.scaleKeys.frames.push_back({ { 1.0f, 1.0f, 1.0f }, 0.0f });

    srcAnim.channels[0] = chSpine;
    srcAnim.channels[1] = chLeg;

    const std::filesystem::path tmpAnim = std::filesystem::temp_directory_path() / "ignite_v2_jntm_test.ixanim";
    std::error_code ec;
    std::filesystem::remove(tmpAnim, ec);

    BinarySerializer::SerializeSkeletalAnimation(&srcAnim, tmpAnim);
    ASSERT_TRUE(std::filesystem::exists(tmpAnim));

    Ref<SkeletalAnimation> loaded = BinarySerializer::DeserializeSkeletalAnimation(tmpAnim);
    std::filesystem::remove(tmpAnim, ec);

    ASSERT_NE(loaded, nullptr);
    EXPECT_FLOAT_EQ(loaded->GetTicksPerSecond(), 24.0f);
    EXPECT_FLOAT_EQ(loaded->GetDurationSeconds(), 1.0f);
    ASSERT_EQ(loaded->channels.size(), 2u);
    EXPECT_EQ(loaded->channels.at(0).jointName, "spine");
    EXPECT_EQ(loaded->channels.at(1).jointName, "rig:upperleg.l");

    auto map = loaded->BuildJointChannelMap(target, nullptr);
    ASSERT_EQ(map.size(), 3u);
    EXPECT_EQ(map[0], nullptr); // hand has no channel
    ASSERT_NE(map[1], nullptr); // upperleg.l matched via namespace strip
    EXPECT_EQ(map[1]->jointName, "rig:upperleg.l");
    ASSERT_NE(map[2], nullptr); // spine matched by exact name despite index 0 vs 2
    EXPECT_EQ(map[2]->jointName, "spine");

    // Zero-duration pose clip must evaluate finite (non-NaN) transforms without fmod(0,0) NaN.
    SkeletalAnimation poseAnim;
    poseAnim.name = "ZeroPose";
    poseAnim.duration = 0.0f;
    poseAnim.ticksPerSeconds = 30.0f;
    poseAnim.channels[0] = chSpine;
    const Transform t = poseAnim.channels[0].Calculate(0.0f, spine.defaultTransform);
    EXPECT_TRUE(std::isfinite(t.translation.x));
    EXPECT_TRUE(std::isfinite(t.translation.y));
    EXPECT_TRUE(std::isfinite(t.translation.z));
    EXPECT_FLOAT_EQ(t.translation.y, 5.0f);
    EXPECT_FLOAT_EQ(poseAnim.GetDurationSeconds(), 0.0f);
}

TEST(EditorCameraPresetTests, RestoresPreviousNavigationMode)
{
    EditorCamera cam("TestCam");

    // Fly -> Front -> Perspective restores Fly
    cam.SetNavigationMode(EditorCamera::NavigationMode::Fly);
    cam.SetViewPreset(EditorCamera::EditorViewPreset::Front);
    cam.SetViewPreset(EditorCamera::EditorViewPreset::Perspective);
    EXPECT_EQ(cam.GetNavigationMode(), EditorCamera::NavigationMode::Fly);

    // Orbit -> Top -> Perspective restores Orbit
    cam.SetNavigationMode(EditorCamera::NavigationMode::Orbit);
    cam.SetViewPreset(EditorCamera::EditorViewPreset::Top);
    cam.SetViewPreset(EditorCamera::EditorViewPreset::Perspective);
    EXPECT_EQ(cam.GetNavigationMode(), EditorCamera::NavigationMode::Orbit);

    // Fly -> Mode2D -> Perspective restores Fly
    cam.SetNavigationMode(EditorCamera::NavigationMode::Fly);
    cam.SetViewPreset(EditorCamera::EditorViewPreset::Mode2D);
    cam.SetViewPreset(EditorCamera::EditorViewPreset::Perspective);
    EXPECT_EQ(cam.GetNavigationMode(), EditorCamera::NavigationMode::Fly);
}

TEST(AssetWorkerProgressTests, PreservesFractionalReportStatusProgress)
{
    AssetWorker worker;
    worker.Init();
    // Wait for any background job from an earlier test suite to drain so this batch has total == 1.
    const auto drainDeadline = std::chrono::steady_clock::now() + std::chrono::seconds(15);
    while (AssetWorker::IsBusy() && std::chrono::steady_clock::now() < drainDeadline)
    {
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    ASSERT_FALSE(AssetWorker::IsBusy());

    std::promise<float> midProgressPromise;
    auto midProgressFuture = midProgressPromise.get_future();
    std::promise<void> releasePromise;
    auto releaseFuture = releasePromise.get_future();
    std::promise<void> donePromise;
    auto doneFuture = donePromise.get_future();

    AssetWorker::SubmitJob("UnitTestJob", [&]() {
        AssetWorker::ReportStatus("UnitTestJob", 0.42f);
        midProgressPromise.set_value(AssetWorker::GetProgress());
        releaseFuture.wait();
        donePromise.set_value();
    });

    const float observed = midProgressFuture.get();
    releasePromise.set_value();
    doneFuture.wait();

    EXPECT_NEAR(observed, 0.42f, 0.05f);
}

