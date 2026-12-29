// Copyright (c) 2026 Evangelion Manuhutu

#include <gtest/gtest.h>
#include <filesystem>
#include <algorithm>

#include "ignite/core/asset_types.hpp"
#include "ignite/core/vfs/vfs.hpp"
#include "ignite/core/input/enhanced_input.hpp"
#include "ignite/core/input/key_codes.hpp"
#include "ignite/audio/sound_cue.hpp"
#include "ignite/animation/animator/animator.hpp"
#include "ignite/animation/animator/animator_controller.hpp"
#include "ignite/animation/skeletal_animation.hpp"
#include "ignite/animation/animation_montage.hpp"
#include "ignite/animation/skeleton.hpp"
#include "ignite/asset/asset_manager.hpp"
#include "ignite/project/project.hpp"
#include "ignite/scene/component.hpp"
#include "ignite/serializer/entity_serializer.hpp"
#include "ignite/serializer/serializer.hpp"
#include "ignite/scene/scene.hpp"
#include "ignite/scene/scene_manager.hpp"
#include "ignite/graphics/ui/ui_data_model.hpp"

using namespace ignite;

namespace
{
    Ref<Project> CreateM1TestProject(const std::string &name)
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

    Ref<SkeletalAnimation> MakeTestClip(const std::string &name, float durationSec, float tps = 30.0f)
    {
        auto clip = CreateRef<SkeletalAnimation>();
        clip->handle = AssetHandle();
        clip->name = name;
        clip->ticksPerSeconds = tps;
        clip->duration = durationSec * tps;
        clip->SetReadyFlag(true);
        return clip;
    }

    Ref<Skeleton> MakeTestSkeleton()
    {
        auto skel = CreateRef<Skeleton>();
        skel->handle = AssetHandle();
        Joint root;
        root.id = 0;
        root.name = "Root";
        root.parentJointId = -1;
        root.defaultTransform = Transform{};
        root.inverseBindPose = glm::mat4(1.0f);
        skel->joints.push_back(root);
        skel->SetReadyFlag(true);
        return skel;
    }
}

TEST(M1AnimationNotifyTests, SoundCueTypeAndExtensionRoundTrip)
{
    EXPECT_EQ(SoundCue::GetStaticType(), AssetType::SoundCue);
    EXPECT_EQ(GetAssetTypeFromExtension(".ixcue"), AssetType::SoundCue);
    EXPECT_EQ(GetAssetExtensionFromType(AssetType::SoundCue), ".ixcue");
    EXPECT_EQ(GetAssetTypeFromExtension(".ixinputaction"), AssetType::InputAction);
    EXPECT_EQ(GetAssetTypeFromExtension(".ixinputctx"), AssetType::InputMappingContext);
    EXPECT_EQ(static_cast<uint32_t>(AssetType::InputAction), 39u);
    EXPECT_EQ(static_cast<uint32_t>(AssetType::InputMappingContext), 40u);
}

TEST(M1AnimationNotifyTests, TriggerExpiryAutoConsumeAndSelfTransition)
{
    Ref<Project> project = CreateM1TestProject("M1AnimTrigger");
    ASSERT_NE(project, nullptr);
    AssetManager *am = AssetManager::GetInstance();
    ASSERT_NE(am, nullptr);

    auto skel = MakeTestSkeleton();
    auto idleClip = MakeTestClip("Idle", 1.0f);
    auto atkClip = MakeTestClip("Attack", 1.0f);
    am->AssignAsset(skel->handle, skel);
    am->AssignAsset(idleClip->handle, idleClip);
    am->AssignAsset(atkClip->handle, atkClip);

    auto ctrl = AnimatorController::Create();
    ctrl->SetSkeletonHandle(skel->handle);
    ctrl->defaultState = "Idle";
    AnimState sIdle; sIdle.name = "Idle"; sIdle.SetAnimationHandle(idleClip->handle);
    AnimState sAtk; sAtk.name = "Attack"; sAtk.SetAnimationHandle(atkClip->handle);
    ctrl->states["Idle"] = sIdle;
    ctrl->states["Attack"] = sAtk;

    AnimParam trig;
    trig.name = "LightAttack";
    trig.type = AnimParam::Type::Trigger;
    ctrl->params["LightAttack"] = trig;

    AnimTransition tr;
    tr.fromState = "";
    tr.toState = "Attack";
    tr.transitionDuration = 0.0f;
    tr.allowSelfTransition = true;
    AnimCondition cond;
    cond.paramName = "LightAttack";
    cond.op = AnimCondition::Op::Equals;
    tr.conditions.push_back(cond);
    ctrl->transitions.push_back(tr);

    AnimatorControllerRuntime rt;
    ctrl->SetTrigger("LightAttack", 0.05f);
    EXPECT_TRUE(ctrl->GetParam("LightAttack")->triggerPending);

    // Expire buffer without ticking transition
    ctrl->SetTrigger("LightAttack", 0.02f);
    ctrl->params["LightAttack"].triggerRemainingSec = 0.005f;
    ctrl->UpdateSkeleton(0.01f, rt, am);
    EXPECT_FALSE(ctrl->GetParam("LightAttack")->triggerPending);
    EXPECT_EQ(rt.currentStateName, "Idle");

    // Fire trigger -> enters Attack and auto-consumes
    ctrl->SetTrigger("LightAttack", 0.12f);
    ctrl->UpdateSkeleton(0.016f, rt, am);
    EXPECT_EQ(rt.currentStateName, "Attack");
    EXPECT_FALSE(ctrl->GetParam("LightAttack")->triggerPending);

    // Fire again while in Attack -> allowSelfTransition restartsAttack
    ctrl->UpdateSkeleton(0.3f, rt, am);
    EXPECT_GT(rt.stateNormalized, 0.2f);
    ctrl->SetTrigger("LightAttack", 0.12f);
    ctrl->UpdateSkeleton(0.016f, rt, am);
    EXPECT_EQ(rt.currentStateName, "Attack");
    EXPECT_FLOAT_EQ(rt.stateNormalized, 0.0f);

    project.reset();
    Project::CloseActive();
}

TEST(M1AnimationNotifyTests, HalfOpenWrapNotifyStatesHitchSkipAndMontageRootMotion)
{
    Ref<Project> project = CreateM1TestProject("M1AnimNotify");
    ASSERT_NE(project, nullptr);
    AssetManager *am = AssetManager::GetInstance();
    ASSERT_NE(am, nullptr);

    auto skel = MakeTestSkeleton();
    auto clip = MakeTestClip("Slash", 1.0f, 30.0f);
    AnimationChannel rootCh;
    rootCh.jointName = "Root";
    rootCh.translationKeys.frames.push_back({ glm::vec3(0.0f, 0.0f, 0.0f), 0.0f });
    rootCh.translationKeys.frames.push_back({ glm::vec3(0.0f, 0.0f, 4.0f), 30.0f });
    clip->channels[0] = rootCh;
    clip->rootMotion = true;

    AnimationTimelineEvent ev;
    ev.normalizedTime = 0.5f;
    ev.name = "Hit";
    ev.action = AnimationTimelineEvent::Action::ScriptCallback;
    ev.socketOrBoneName = "RightHand";
    ev.volumeMultiplier = 0.8f;
    ev.pitchVariance = 0.1f;
    ev.surfaceLookup = true;
    clip->timelineEvents.push_back(ev);
    clip->notifyStates["Hitbox"] = AnimNotif(0.2f, 0.4f);

    // Binary serialize/deserialize round-trip preserves NTEX extended metadata & notifyStates
    const std::filesystem::path clipPath = project->GetDirectory() / "slash.ixanim";
    ASSERT_TRUE(clip->Serialize(clipPath));
    auto loadedClip = SkeletalAnimation::Deserialize(clipPath);
    ASSERT_NE(loadedClip, nullptr);
    ASSERT_EQ(loadedClip->timelineEvents.size(), 1u);
    EXPECT_EQ(loadedClip->timelineEvents[0].socketOrBoneName, "RightHand");
    EXPECT_FLOAT_EQ(loadedClip->timelineEvents[0].volumeMultiplier, 0.8f);
    EXPECT_FLOAT_EQ(loadedClip->timelineEvents[0].pitchVariance, 0.1f);
    EXPECT_TRUE(loadedClip->timelineEvents[0].surfaceLookup);
    EXPECT_TRUE(loadedClip->notifyStates.contains("Hitbox"));

    am->AssignAsset(skel->handle, skel);
    am->AssignAsset(clip->handle, clip);

    auto ctrl = AnimatorController::Create();
    ctrl->SetSkeletonHandle(skel->handle);
    ctrl->defaultState = "Slash";
    AnimState s; s.name = "Slash"; s.SetAnimationHandle(clip->handle);
    ctrl->states["Slash"] = s;

    // Hitch-skip over entire [0.2, 0.4] range and point event 0.5 in one big step (0.0 -> 0.6)
    AnimatorControllerRuntime rt;
    ctrl->UpdateSkeleton(0.6f, rt, am);
    EXPECT_EQ(rt.firedPointNotifies.size(), 1u);
    EXPECT_EQ(rt.firedPointNotifies[0].name, "Hit");
    EXPECT_GE(rt.firedNotifyStateEvents.size(), 3u);
    EXPECT_EQ(rt.firedNotifyStateEvents[0].phase, FiredAnimNotifyStateEvent::Phase::Begin);
    EXPECT_EQ(rt.firedNotifyStateEvents[2].phase, FiredAnimNotifyStateEvent::Phase::End);

    // Montage root motion extraction
    auto mnt = CreateRef<AnimationMontage>();
    mnt->handle = AssetHandle();
    mnt->SetAnimationHandle(clip->handle);
    mnt->SetSkeletonHandle(skel->handle);
    am->AssignAsset(mnt->handle, mnt);

    AnimatorControllerRuntime mrt;
    mrt.PlayMontage(mnt->handle, 0.0f, 0.0f, 1.0f, false);
    ctrl->UpdateSkeleton(0.25f, mrt, am);
    EXPECT_TRUE(mrt.hasRootMotion);
    EXPECT_NEAR(mrt.rootMotionDelta.z, 1.0f, 0.05f);

    project.reset();
    Project::CloseActive();
}

TEST(M1EnhancedInputTests, AssetRoundTripModifiersTriggersPriorityAndDataModel)
{
    Ref<Project> project = CreateM1TestProject("M1EnhancedInput");
    ASSERT_NE(project, nullptr);

    auto ia = InputAction::Create("Dodge", InputValueType::Digital);
    const std::filesystem::path iaPath = project->GetDirectory() / "IA_Dodge.ixinputaction";
    ASSERT_TRUE(ia->Serialize(iaPath));
    auto iaLoaded = InputAction::Deserialize(iaPath);
    ASSERT_NE(iaLoaded, nullptr);
    EXPECT_EQ(iaLoaded->name, "Dodge");
    EXPECT_EQ(iaLoaded->valueType, InputValueType::Digital);

    // Modifiers: DeadZone + Negate + Swizzle + Scalar + ResponseCurve
    glm::vec2 smooth(0.0f);
    std::vector<InputModifierDesc> mods;
    InputModifierDesc dz; dz.type = InputModifierType::DeadZone; dz.lowerThreshold = 0.2f; mods.push_back(dz);
    InputModifierDesc neg; neg.type = InputModifierType::Negate; neg.negateX = true; mods.push_back(neg);
    InputModifierDesc sw; sw.type = InputModifierType::SwizzleAxis; mods.push_back(sw);
    InputModifierDesc sc; sc.type = InputModifierType::Scalar; sc.scaleY = 2.0f; mods.push_back(sc);
    InputModifierDesc rc; rc.type = InputModifierType::ResponseCurve; rc.exponent = 1.0f; mods.push_back(rc);
    EXPECT_EQ(EnhancedInputSubsystem::ApplyModifiers(glm::vec2(0.1f, 0.0f), mods, smooth, 0.016f), glm::vec2(0.0f));
    const glm::vec2 out = EnhancedInputSubsystem::ApplyModifiers(glm::vec2(0.6f, 0.0f), mods, smooth, 0.016f);
    EXPECT_NEAR(out.y, -1.0f, 1e-3f);

    // Intra-context shared key: Tap (Dodge) + Hold (Sprint) both evaluate on Space
    auto baseCtx = InputMappingContext::Create("Base");
    EnhancedInputBinding tapB;
    tapB.actionName = "Dodge";
    tapB.sourceType = InputPhysicalSourceType::Key;
    tapB.sourceCode = static_cast<uint32_t>(Key::Space);
    InputTriggerDesc tapT; tapT.type = InputTriggerType::Tap; tapT.maxTapTime = 0.2f;
    tapB.triggers.push_back(tapT);
    baseCtx->bindings.push_back(tapB);

    EnhancedInputBinding holdB;
    holdB.actionName = "Sprint";
    holdB.sourceType = InputPhysicalSourceType::Key;
    holdB.sourceCode = static_cast<uint32_t>(Key::Space);
    InputTriggerDesc holdT; holdT.type = InputTriggerType::Hold; holdT.holdTime = 0.25f; holdT.isOneShot = true;
    holdB.triggers.push_back(holdT);
    baseCtx->bindings.push_back(holdB);

    const std::filesystem::path ctxPath = project->GetDirectory() / "IMC_Base.ixinputctx";
    ASSERT_TRUE(baseCtx->Serialize(ctxPath));
    ASSERT_NE(InputMappingContext::Deserialize(ctxPath), nullptr);

    // Priority PauseMenu blocks Base on Space
    auto pauseCtx = InputMappingContext::Create("Pause");
    EnhancedInputBinding pauseB;
    pauseB.actionName = "PauseConfirm";
    pauseB.sourceType = InputPhysicalSourceType::Key;
    pauseB.sourceCode = static_cast<uint32_t>(Key::Space);
    InputTriggerDesc pressT; pressT.type = InputTriggerType::Pressed;
    pauseB.triggers.push_back(pressT);
    pauseCtx->bindings.push_back(pauseB);

    EnhancedInputSubsystem ei;
    ei.PushContext(baseCtx, 0);

    bool spaceDown = true;
    InputQuerySnapshot snap;
    snap.isKeyDown = [&](uint32_t kc) { return kc == static_cast<uint32_t>(Key::Space) && spaceDown; };
    snap.activeDevice = InputDeviceType::Xbox;

    // Short press -> Tap Dodge fires on release
    ei.Evaluate(0.05f, snap);
    spaceDown = false;
    ei.Evaluate(0.05f, snap);
    auto evs = ei.DrainEvents();
    bool dodgeFired = std::any_of(evs.begin(), evs.end(), [](const FiredInputActionEvent &e) {
        return e.actionName == "Dodge" && e.eventType == InputTriggerEvent::Triggered;
    });
    EXPECT_TRUE(dodgeFired);

    // Long hold -> Hold Sprint fires
    spaceDown = true;
    ei.Evaluate(0.15f, snap);
    ei.Evaluate(0.15f, snap);
    evs = ei.DrainEvents();
    bool sprintFired = std::any_of(evs.begin(), evs.end(), [](const FiredInputActionEvent &e) {
        return e.actionName == "Sprint" && e.eventType == InputTriggerEvent::Triggered;
    });
    EXPECT_TRUE(sprintFired);

    // Push PauseMenu (priority 100) -> blocks Base Dodge/Sprint on Space
    ei.PushContext(pauseCtx, 100);
    spaceDown = false;
    ei.Evaluate(0.016f, snap);
    spaceDown = true;
    ei.Evaluate(0.016f, snap);
    evs = ei.DrainEvents();
    EXPECT_TRUE(std::any_of(evs.begin(), evs.end(), [](const FiredInputActionEvent &e) { return e.actionName == "PauseConfirm"; }));
    EXPECT_FALSE(std::any_of(evs.begin(), evs.end(), [](const FiredInputActionEvent &e) { return e.actionName == "Dodge" || e.actionName == "Sprint"; }));

    // Glyph helper
    EXPECT_EQ(std::string(EnhancedInputSubsystem::DeviceTypeToString(InputDeviceType::Xbox)), "xbox");
    EXPECT_EQ(ei.GetGlyphForAction("Dodge", InputDeviceType::KeyboardMouse), "Space");

    project.reset();
    Project::CloseActive();
}

TEST(M1CharacterControllerFeelTests, CoyoteJumpBufferAndSerializationRoundTrip)
{
    Ref<Project> project = CreateM1TestProject("M1CCFeel");
    ASSERT_NE(project, nullptr);

    Ref<Scene> scene = CreateRef<Scene>(project.get());
    Entity player = SceneManager::CreateEmptyEntity(scene.get(), "Player");
    auto &cc = player.AddComponent<CharacterControllerComponent>();
    cc.coyoteTime = 0.14f;
    cc.jumpBufferTime = 0.18f;
    cc.airControlFactor = 0.6f;
    cc.slopeSlideSpeed = 5.0f;
    cc.inheritMovingPlatformRotation = false;
    cc.rootMotionMode = CharacterRootMotionMode::RootMotionFull;

    cc.groundState = physics::GroundState::InAir;
    cc.timeSinceGrounded = 0.10f;
    EXPECT_TRUE(cc.CanJump());
    cc.timeSinceGrounded = 0.20f;
    EXPECT_FALSE(cc.CanJump());
    cc.RequestJump(7.5f);
    EXPECT_FLOAT_EQ(cc.jumpBufferRemaining, 0.18f);
    EXPECT_FLOAT_EQ(cc.pendingJumpSpeed, 7.5f);

    const std::filesystem::path file = project->GetDirectory() / "cc_feel.json";
    {
        Serializer sr(file);
        EntitySerializer::SerializeEntity(sr, player);
        sr.Serialize();
    }
    Ref<Scene> loaded = CreateRef<Scene>(project.get());
    {
        JsonNode root = Serializer::Deserialize(file);
        EntitySerializer::DeserializeEntity(root, loaded.get(), project.get());
    }
    Entity lp = SceneManager::GetEntity(loaded.get(), "Player");
    ASSERT_TRUE(lp.IsValid());
    const auto &lcc = lp.GetComponent<CharacterControllerComponent>();
    EXPECT_FLOAT_EQ(lcc.coyoteTime, 0.14f);
    EXPECT_FLOAT_EQ(lcc.jumpBufferTime, 0.18f);
    EXPECT_FLOAT_EQ(lcc.airControlFactor, 0.6f);
    EXPECT_FLOAT_EQ(lcc.slopeSlideSpeed, 5.0f);
    EXPECT_FALSE(lcc.inheritMovingPlatformRotation);
    EXPECT_EQ(lcc.rootMotionMode, CharacterRootMotionMode::RootMotionFull);

    loaded.reset();
    scene.reset();
    project.reset();
    Project::CloseActive();
}
