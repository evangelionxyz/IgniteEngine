// Copyright (c) 2026 Evangelion Manuhutu

#include "ignite_pch.hpp"

#include "animator_controller.hpp"

#include "ignite/asset/asset_manager.hpp"
#include "ignite/animation/skeleton.hpp"
#include "ignite/animation/skeletal_animation.hpp"
#include "ignite/animation/blend_space.hpp"
#include "ignite/animation/animation_montage.hpp"
#include "ignite/audio/fmod_sound.hpp"
#include "ignite/core/logger.hpp"

#include "ignite/core/profiler/profiler.hpp"

#pragma warning(push)
#pragma warning(disable : 4275 4251)
#include <yaml-cpp/yaml.h>
#pragma warning(pop)

#include <glm/gtx/quaternion.hpp>
#include <glm/gtc/matrix_transform.hpp>

namespace ignite
{
    AnimState::~AnimState() = default;

	void AnimState::SetAnimationHandle(const AssetHandle &animationHandle)
	{
		SetMotion(MotionType::SkeletalAnimation, animationHandle);
	}

    void AnimState::SetBlendSpaceHandle(const AssetHandle &blendSpaceHandle)
    {
        SetMotion(MotionType::BlendSpace, blendSpaceHandle);
    }

    void AnimState::SetMotion(MotionType type, const AssetHandle &motionHandle)
    {
        m_MotionType = type;
        m_MotionHandle = motionHandle;
    }

	AnimatorController::~AnimatorController()
	{
        states.clear();
	}

    void AnimatorController::CollectDependencies(std::vector<AssetHandle> &outDeps) const
    {
        if (m_SkeletonHandle != AssetHandle(0))
            outDeps.push_back(m_SkeletonHandle);
        for (const auto &[_, state] : states)
        {
            const AssetHandle motionHandle = state.GetMotionHandle();
            if (motionHandle != AssetHandle(0))
                outDeps.push_back(motionHandle);
        }
        for (const auto &layer : layers)
        {
            if (layer.clipHandle != AssetHandle(0))
                outDeps.push_back(layer.clipHandle);
        }
    }

	Ref<AnimatorController> AnimatorController::Clone(const Ref<AnimatorController> &other)
	{
        Ref<AnimatorController> cloneAnim = CreateRef<AnimatorController>(*other);
        cloneAnim->handle = AssetHandle();
        cloneAnim->SetSkeletonHandle(other->GetSkeletonHandle());
        return cloneAnim;
	}

	void AnimatorController::SetSkeletonHandle(const AssetHandle &skeletonHandle)
	{
		m_SkeletonHandle = skeletonHandle;
	}

	std::string AnimatorController::EvaluateTransitions(const std::string &currentState, float normalizedTime) const
    {
        const AnimTransition *matching = FindMatchingTransition(currentState, normalizedTime);
        return matching ? matching->toState : std::string{};
    }

    const AnimTransition *AnimatorController::FindMatchingTransition(const std::string &currentState, float normalizedTime) const
    {
        IGN_PROFILE_FUNCTION();

        for (const auto &tr : transitions)
        {
            // Match: from current state OR "Any State" (empty from)
            const bool fromMatches = tr.fromState.empty() || tr.fromState == currentState;
            if (!fromMatches)
                continue;

            // Exit time check
            if (tr.hasExitTime && normalizedTime < tr.exitTime)
                continue;

            // All conditions must pass
            bool allPass = true;
            for (const auto &cond : tr.conditions)
            {
                if (cond.paramName.empty())
                {
                    LOG_WARN("[AnimatorController] Transition '{}' -> '{}' has a condition with an empty param name — transition is permanently blocked. Fix the animator data.",
                        tr.fromState.empty() ? "AnyState" : tr.fromState, tr.toState);
                    allPass = false;
                    break;
                }

                const AnimParam *param = GetParam(cond.paramName);
                if (!param)
                {
                    LOG_WARN("[AnimatorController] Transition '{}' -> '{}' references unknown param '{}' — transition is permanently blocked. Fix the animator data.",
                        tr.fromState.empty() ? "AnyState" : tr.fromState, tr.toState, cond.paramName);
                    allPass = false;
                    break;
                }

                if (!anim_utils::EvalCondition(cond, param))
                {
                    allPass = false;
                    break;
                }
            }

            if (allPass)
                return &tr;
        }

        return nullptr;
    }

    AnimState *AnimatorController::FindState(const std::string &name)
    {
        auto it = states.find(name);
        if (it != states.end())
            return &it->second;
        return nullptr;
    }

    const AnimState *AnimatorController::FindState(const std::string &name) const
    {
		auto it = states.find(name);
		if (it != states.end())
			return &it->second;
		return nullptr;
    }

    bool AnimatorController::Serialize(const std::filesystem::path &filepath)
    {
        YAML::Emitter out;
        out << YAML::BeginMap;
        out << YAML::Key << "AnimatorController" << YAML::Value << YAML::BeginMap;
        out << YAML::Key << "DefaultState" << YAML::Value << defaultState;
        out << YAML::Key << "SkeletonHandle" << YAML::Value << static_cast<uint64_t>(GetSkeletonHandle());

        out << YAML::Key << "States" << YAML::Value << YAML::BeginSeq;
        for (const auto &[name, state] : states)
        {
            out << YAML::BeginMap;
            out << YAML::Key << "Name" << YAML::Value << name;
            out << YAML::Key << "MotionType" << YAML::Value << (state.GetMotionType() == AnimState::MotionType::BlendSpace ? "BlendSpace" : "SkeletalAnimation");
            out << YAML::Key << "MotionHandle" << YAML::Value << static_cast<uint64_t>(state.GetMotionHandle());
            // Keep this field for older tools which only understand clipstate.
            out << YAML::Key << "AnimHandle" << YAML::Value << static_cast<uint64_t>(state.GetAnimationAssetHandle());
            out << YAML::Key << "EditorPos" << YAML::Value << YAML::Flow << YAML::BeginSeq << state.editorPos.x << state.editorPos.y << YAML::EndSeq;
            out << YAML::EndMap;
        }
        out << YAML::EndSeq;

        out << YAML::Key << "Params" << YAML::Value << YAML::BeginSeq;
        for (const auto &[name, param] : params)
        {
            out << YAML::BeginMap;
            out << YAML::Key << "Name" << YAML::Value << name;
            out << YAML::Key << "Type" << YAML::Value << anim_utils::ParamTypeToStr(param.type);
            switch (param.type)
            {
                case AnimParam::Type::Float: out << YAML::Key << "Value" << YAML::Value << param.floatVal; break;
                case AnimParam::Type::Int: out << YAML::Key << "Value" << YAML::Value << param.intVal; break;
                case AnimParam::Type::Bool: out << YAML::Key << "Value" << YAML::Value << param.boolVal; break;
                case AnimParam::Type::String: out << YAML::Key << "Value" << YAML::Value << param.strVal; break;
                default: break;
            }
            out << YAML::EndMap;
        }
        out << YAML::EndSeq;

        out << YAML::Key << "Transitions" << YAML::Value << YAML::BeginSeq;
        for (const auto &tr : transitions)
        {
            out << YAML::BeginMap;
            out << YAML::Key << "From" << YAML::Value << tr.fromState;
            out << YAML::Key << "To" << YAML::Value << tr.toState;
            out << YAML::Key << "HasExitTime" << YAML::Value << tr.hasExitTime;
            out << YAML::Key << "ExitTime" << YAML::Value << tr.exitTime;
            out << YAML::Key << "TransitionDuration" << YAML::Value << tr.transitionDuration;
            out << YAML::Key << "AllowSelfTransition" << YAML::Value << tr.allowSelfTransition;

            out << YAML::Key << "Conditions" << YAML::Value << YAML::BeginSeq;
            for (const auto &cond : tr.conditions)
            {
                out << YAML::BeginMap;
                out << YAML::Key << "Param" << YAML::Value << cond.paramName;
                out << YAML::Key << "Op" << YAML::Value << anim_utils::OpToStr(cond.op);

                const AnimParam *param = GetParam(cond.paramName);
                if (param)
                {
                    switch (param->type)
                    {
                        case AnimParam::Type::Float: out << YAML::Key << "Threshold" << YAML::Value << cond.floatThreshold; break;
                        case AnimParam::Type::Int: out << YAML::Key << "Threshold" << YAML::Value << cond.intThreshold; break;
                        case AnimParam::Type::Bool: out << YAML::Key << "Threshold" << YAML::Value << cond.boolThreshold; break;
                        case AnimParam::Type::String: out << YAML::Key << "Threshold" << YAML::Value << cond.strThreshold; break;
                        default: break;
                    }
                }
                else
                {
                    out << YAML::Key << "Threshold" << YAML::Value << cond.floatThreshold;
                }

                out << YAML::EndMap;
            }
            out << YAML::EndSeq;
            out << YAML::EndMap;
        }
        out << YAML::EndSeq;

        out << YAML::Key << "Layers" << YAML::Value << YAML::BeginSeq;
        for (const auto &layer : layers)
        {
            out << YAML::BeginMap;
            out << YAML::Key << "Name" << YAML::Value << layer.name;
            out << YAML::Key << "ClipHandle" << YAML::Value << static_cast<uint64_t>(layer.clipHandle);
            out << YAML::Key << "Weight" << YAML::Value << layer.weight;
            out << YAML::Key << "BlendMode" << YAML::Value << static_cast<int>(layer.blendMode);
            out << YAML::Key << "Loop" << YAML::Value << layer.loop;
            out << YAML::Key << "Enabled" << YAML::Value << layer.enabled;
            if (!layer.maskedJoints.empty())
            {
                out << YAML::Key << "MaskedJoints" << YAML::Value << YAML::Flow << YAML::BeginSeq;
                for (int32_t j : layer.maskedJoints)
                    out << j;
                out << YAML::EndSeq;
            }
            out << YAML::EndMap;
        }
        out << YAML::EndSeq;

        out << YAML::EndMap;
        out << YAML::EndMap;

        std::ofstream file(filepath);
        if (!file.is_open())
        {
            LOG_ERROR("[AnimatorController] Failed to open file for writing: {}", filepath.string());
            return false;
        }

        file << out.c_str();
        SetDirtyFlag(false);
        return true;
    }

    Ref<AnimatorController> AnimatorController::Deserialize(const std::filesystem::path &filepath)
    {
        if (!std::filesystem::exists(filepath))
        {
            LOG_ERROR("[AnimatorController] File does not exists {}", filepath.string());
            return nullptr;
        }

        YAML::Node root;
        try
        {
            root = YAML::LoadFile(filepath.string());
        }
        catch (const YAML::Exception &e)
        {
            LOG_ERROR("[AnimatorController] YAML parse error: {}", e.what());
            return nullptr;
        }

        YAML::Node node = root["AnimatorController"];
        if (!node)
            return nullptr;

        auto assetManager = AssetManager::GetInstance();

        auto ctrl = CreateRef<AnimatorController>();
        if (auto n = node["DefaultState"]) ctrl->defaultState = n.as<std::string>();
        if (auto n = node["SkeletonHandle"]) ctrl->m_SkeletonHandle = AssetHandle(n.as<uint64_t>());

        if (YAML::Node statesNode = node["States"]; statesNode && statesNode.IsSequence())
        {
			// Preallocate states vector to avoid multiple reallocations - destruction of AnimState objects can be expensive due to asset pin management.
            ctrl->states.reserve(statesNode.size());
            for (const auto &sn : statesNode)
            {
                AnimState state;
                if (auto n = sn["Name"]) state.name = n.as<std::string>();

                const auto type = sn["MotionType"] && sn["MotionType"].as<std::string>() == "BlendSpace"
                    ? AnimState::MotionType::BlendSpace : AnimState::MotionType::SkeletalAnimation;

                if (auto n = sn["MotionHandle"]) state.SetMotion(type, AssetHandle(n.as<uint64_t>()));
                else if (auto n = sn["AnimHandle"]) state.SetAnimationHandle(AssetHandle(n.as<uint64_t>()));

                if (auto n = sn["EditorPos"]; n && n.IsSequence() && n.size() == 2)
                    state.editorPos = { n[0].as<float>(), n[1].as<float>() };

                ctrl->states.emplace(state.name, state);
            }
        }

        if (YAML::Node paramsNode = node["Params"]; paramsNode && paramsNode.IsSequence())
        {
            ctrl->params.reserve(paramsNode.size());
            for (const auto &pn : paramsNode)
            {
                AnimParam param;
                if (auto n = pn["Name"]) param.name = n.as<std::string>();
                if (auto n = pn["Type"]) param.type = anim_utils::StrToParamType(n.as<std::string>());
                if (auto n = pn["Value"])
                {
                    switch (param.type)
                    {
                    case AnimParam::Type::Float: param.floatVal = n.as<float>(); break;
                    case AnimParam::Type::Int: param.intVal = n.as<int>(); break;
                    case AnimParam::Type::Bool: param.boolVal = n.as<bool>(); break;
                    case AnimParam::Type::String: param.strVal = n.as<std::string>(); break;
                        default: break;
                    }
                }

                ctrl->params.emplace(param.name, param);
            }
        }

        if (YAML::Node transitionsNode = node["Transitions"]; transitionsNode && transitionsNode.IsSequence())
        {
            for (const auto &tn : transitionsNode)
            {
                AnimTransition tr;
                if (auto n = tn["From"]) tr.fromState = n.as<std::string>();
                if (auto n = tn["To"]) tr.toState = n.as<std::string>();
                if (auto n = tn["HasExitTime"]) tr.hasExitTime = n.as<bool>();
                if (auto n = tn["ExitTime"]) tr.exitTime = n.as<float>();
                if (auto n = tn["TransitionDuration"]) tr.transitionDuration = n.as<float>();
                if (auto n = tn["AllowSelfTransition"]) tr.allowSelfTransition = n.as<bool>();

                if (YAML::Node condsNode = tn["Conditions"]; condsNode && condsNode.IsSequence())
                {
                    for (const auto &cn : condsNode)
                    {
                        AnimCondition cond;
                        if (auto n = cn["Param"]) cond.paramName = n.as<std::string>();
                        if (auto n = cn["Op"]) cond.op = anim_utils::StrToOp(n.as<std::string>());

                        const AnimParam *param = ctrl->GetParam(cond.paramName);
                        if (auto n = cn["Threshold"])
                        {
                            if (param)
                            {
                                switch (param->type)
                                {
                                    case AnimParam::Type::Float: cond.floatThreshold = n.as<float>(); break;
                                    case AnimParam::Type::Int: cond.intThreshold = n.as<int>(); break;
                                    case AnimParam::Type::Bool: cond.boolThreshold = n.as<bool>(); break;
                                    case AnimParam::Type::String: cond.strThreshold = n.as<std::string>(); break;
                                    default: break;
                                }
                            }
                            else
                            {
                                try { cond.floatThreshold = n.as<float>(); } catch (...) {}
                            }
                        }

                        tr.conditions.push_back(cond);
                    }
                }

                ctrl->transitions.push_back(tr);
            }
        }

        if (YAML::Node layersNode = node["Layers"]; layersNode && layersNode.IsSequence())
        {
            ctrl->layers.reserve(layersNode.size());
            for (const auto &ln : layersNode)
            {
                AnimLayer layer;
                if (auto n = ln["Name"]) layer.name = n.as<std::string>();
                if (auto n = ln["ClipHandle"]) layer.clipHandle = AssetHandle(n.as<uint64_t>());
                if (auto n = ln["Weight"]) layer.weight = n.as<float>();
                if (auto n = ln["BlendMode"]) layer.blendMode = static_cast<AnimLayerBlendMode>(n.as<int>());
                if (auto n = ln["Loop"]) layer.loop = n.as<bool>();
                if (auto n = ln["Enabled"]) layer.enabled = n.as<bool>();
                if (YAML::Node maskNode = ln["MaskedJoints"]; maskNode && maskNode.IsSequence())
                {
                    for (const auto &jn : maskNode)
                        layer.maskedJoints.push_back(jn.as<int32_t>());
                }
                ctrl->layers.push_back(std::move(layer));
            }
        }

        ctrl->SetDirtyFlag(false);
        return ctrl;
    }

    Ref<AnimatorController> AnimatorController::Create()
    {
        auto ctrl = CreateRef<AnimatorController>();
        return ctrl;
    }

    bool AnimatorController::UpdateSkeleton(float deltaTime, AnimatorControllerRuntime &runtime, AssetManager *assetManager)
    {
        IGN_PROFILE_FUNCTION();

        if (!assetManager || GetSkeletonHandle() == AssetHandle(0))
            return false;

        Ref<Skeleton> skeleton = assetManager->GetAsset<Skeleton>(GetSkeletonHandle());
        if (!skeleton)
            return false;

        if (runtime.currentStateName.empty())
        {
            runtime.currentStateName = !defaultState.empty()
                ? defaultState
                : (states.empty() ? std::string{} : states.begin()->first); // get key of state
            runtime.stateElapsed = 0.0f;
            runtime.stateNormalized = 0.0f;
        }

        const AnimState *state = FindState(runtime.currentStateName);
        if (!state && !states.empty())
        {
            runtime.currentStateName = states.begin()->first; // get key of state
            state = FindState(runtime.currentStateName);
            runtime.stateElapsed = 0.0f;
            runtime.stateNormalized = 0.0f;
        }

        auto resolveMotion = [&](const AnimState *motionState, std::vector<std::pair<Ref<SkeletalAnimation>, float>> &outContrib) -> bool
        {
            IGN_PROFILE_SCOPE("Animator - Resolve Motion");
            outContrib.clear();
            if (!motionState || motionState->GetMotionHandle() == AssetHandle(0))
                return false;

            if (motionState->GetMotionType() == AnimState::MotionType::SkeletalAnimation)
            {
                Ref<SkeletalAnimation> animation = assetManager->GetAsset<SkeletalAnimation>(motionState->GetMotionHandle());
                if (animation) outContrib.emplace_back(animation, 1.0f);
            }
            else
            {
                Ref<BlendSpace> blendSpace = assetManager->GetAsset<BlendSpace>(motionState->GetMotionHandle());
                if (!blendSpace) return false;
                const AnimParam *x = GetParam(blendSpace->axisXName);
                const AnimParam *y = GetParam(blendSpace->axisYName);
                const glm::vec2 rawInput(
                    x && x->type == AnimParam::Type::Float ? x->floatVal : 0.0f,
                    y && y->type == AnimParam::Type::Float ? y->floatVal : 0.0f);

                // Advance smoothed input using the BlendSpace's smoothing settings.
                // Runtime smoothing state (smoothedInput, velocity) is stored per-instance in 'runtime'.
                const glm::vec2 smoothedInput = blendSpace->AdvanceSmoothedInput(
                    rawInput,
                    runtime.blendSpaceSmoothedInput,
                    runtime.blendSpaceVelocity,
                    deltaTime);

                for (const BlendSpaceWeight &weight : blendSpace->Evaluate(smoothedInput))
                {
                    Ref<SkeletalAnimation> animation = assetManager->GetAsset<SkeletalAnimation>(weight.GetAnimationAssetHandle());
                    if (animation && animation->duration >= 0.0f)
                        outContrib.emplace_back(animation, weight.weight);
                }
            }
            return !outContrib.empty();
        };

        std::vector<std::pair<Ref<SkeletalAnimation>, float>> sourceContribs;
        if (!resolveMotion(state, sourceContribs))
            return false;

        runtime.previousStateNormalized = runtime.stateNormalized;
        runtime.stateElapsed += deltaTime;

        // Calculate effective weighted duration of current motion
        float effectiveDuration = 0.0f;
        {
			IGN_PROFILE_SCOPE_COLOR("Animator - Calculate Effectuve Weighted Duration", tracy::Color::Crimson);

			for (const auto &[anim, weight] : sourceContribs)
			{
				const float durSec = anim->GetDurationSeconds();
				effectiveDuration += durSec * weight;
			}

			if (effectiveDuration > 0.0001f)
			{
				runtime.stateNormalized = std::fmod(runtime.stateNormalized + (deltaTime / effectiveDuration), 1.0f);
				if (runtime.stateNormalized < 0.0f)
					runtime.stateNormalized += 1.0f;
			}
			else
			{
				runtime.stateNormalized = 0.0f;
			}
        }


        // Tick Trigger input-buffer timers before evaluating transitions
        for (auto &[_, param] : params)
        {
            if (param.type == AnimParam::Type::Trigger && param.triggerPending && param.triggerRemainingSec > 0.0f)
            {
                param.triggerRemainingSec -= deltaTime;
                if (param.triggerRemainingSec <= 0.0f)
                {
                    param.triggerPending = false;
                    param.triggerRemainingSec = 0.0f;
                }
            }
        }

        // Clear per-frame notify outputs
        runtime.firedPointNotifies.clear();
        runtime.firedNotifyStateEvents.clear();
        runtime.triggeredEventIndices.clear();
        runtime.eventSourceAnimation = AssetHandle(0);

        auto CrossedNormalizedInterval = [](float marker, float prevNorm, float currNorm, bool wrapped, bool isFirstStep) -> bool
        {
            marker = std::clamp(marker, 0.0f, 1.0f);
            if (!wrapped)
            {
                if (isFirstStep && marker <= 1e-6f && currNorm > 0.0f)
                    return true;
                return (marker > prevNorm && marker <= currNorm);
            }
            return (marker > prevNorm && marker <= 1.0f) || (marker >= 0.0f && marker <= currNorm);
        };

        auto EvaluateRangeNotifies = [&](const std::unordered_map<std::string, AnimNotif> &ranges,
                                         float prevN, float currN, bool wrapped,
                                         std::unordered_map<std::string, ActiveAnimNotifyState> &outNextActive)
        {
            for (const auto &[nsName, ns] : ranges)
            {
                const float s = std::clamp(ns.startTime, 0.0f, 1.0f);
                const float e = std::clamp(ns.endTime, s, 1.0f);
                if (e <= s) continue;

                const bool inRangeNow = (currN >= s && currN <= e);
                const bool hitchSkipped = (!wrapped && prevN < s && currN > e)
                    || (wrapped && ((prevN < s && 1.0f > e) || (0.0f < s && currN > e)));

                if (inRangeNow)
                {
                    const float progress = std::clamp((currN - s) / std::max(1e-5f, e - s), 0.0f, 1.0f);
                    outNextActive[nsName] = ActiveAnimNotifyState{ nsName, s, e, progress };
                }
                else if (hitchSkipped && !runtime.activeNotifyStates.contains(nsName))
                {
                    runtime.firedNotifyStateEvents.push_back({ FiredAnimNotifyStateEvent::Phase::Begin, nsName, deltaTime, 0.0f });
                    runtime.firedNotifyStateEvents.push_back({ FiredAnimNotifyStateEvent::Phase::Tick, nsName, deltaTime, 1.0f });
                    runtime.firedNotifyStateEvents.push_back({ FiredAnimNotifyStateEvent::Phase::End, nsName, deltaTime, 1.0f });
                }
            }
        };

        const bool isFirstClipStep = (runtime.stateElapsed <= deltaTime + 1e-6f);
        const float prevNorm = runtime.previousStateNormalized;
        const float currNorm = runtime.stateNormalized;
        const bool clipWrapped = (currNorm < prevNorm);

        // State Transition Handling
        auto consumeTriggersFor = [&](const AnimTransition &tr)
        {
            for (const auto &cond : tr.conditions)
            {
                if (AnimParam *p = GetParam(cond.paramName); p && p->type == AnimParam::Type::Trigger)
                {
                    p->triggerPending = false;
                    p->triggerRemainingSec = 0.0f;
                }
            }
        };

        if (runtime.isTransitioning)
        {
            runtime.transitionElapsed += deltaTime;
            if (runtime.transitionDuration > 0.0001f && runtime.transitionElapsed >= runtime.transitionDuration)
            {
                runtime.currentStateName = runtime.transitionTargetState;
                runtime.stateElapsed = 0.0f;
                // Preserve phase synchronization when transition finishes
                runtime.previousStateNormalized = runtime.stateNormalized;
                runtime.isTransitioning = false;
                runtime.transitionTargetState.clear();
                runtime.transitionElapsed = 0.0f;

                state = FindState(runtime.currentStateName);
                if (!resolveMotion(state, sourceContribs))
                    return false;
            }
        }
        else
        {
            IGN_PROFILE_SCOPE_COLOR("Animator - Matching Transition", tracy::Color::Aqua);

            const AnimTransition *matchingTr = FindMatchingTransition(runtime.currentStateName, runtime.stateNormalized);
            if (matchingTr && (matchingTr->toState != runtime.currentStateName || matchingTr->allowSelfTransition))
            {
                if (const AnimState *nextState = FindState(matchingTr->toState); nextState && nextState->GetMotionHandle() != AssetHandle(0))
                {
                    const bool isSelf = (matchingTr->toState == runtime.currentStateName);
                    consumeTriggersFor(*matchingTr);
                    if (matchingTr->transitionDuration > 0.0001f && !isSelf)
                    {
                        runtime.isTransitioning = true;
                        runtime.transitionTargetState = matchingTr->toState;
                        runtime.transitionDuration = matchingTr->transitionDuration;
                        runtime.transitionElapsed = 0.0f;
                    }
                    else
                    {
                        runtime.currentStateName = matchingTr->toState;
                        runtime.stateElapsed = 0.0f;
                        if (isSelf)
                        {
                            runtime.stateNormalized = 0.0f;
                            runtime.previousStateNormalized = 0.0f;
                        }
                        else
                        {
                            runtime.previousStateNormalized = runtime.stateNormalized;
                        }
                        state = nextState;
                        if (!resolveMotion(state, sourceContribs))
                            return false;
                    }
                }
            }
        }

        // Evaluate target motion if transitioning
        std::vector<std::pair<Ref<SkeletalAnimation>, float>> targetContribs;
        if (runtime.isTransitioning)
        {
            const AnimState *targetState = FindState(runtime.transitionTargetState);
            resolveMotion(targetState, targetContribs);
        }

        // Dominant-clip notify evaluation (eliminates duplicate BlendSpace footsteps and channel stealing)
        std::unordered_map<std::string, ActiveAnimNotifyState> nextActiveNotifyStates;
        if (!sourceContribs.empty())
        {
            IGN_PROFILE_SCOPE_COLOR("Animator - Event Evaluation", tracy::Color::Aqua);

            size_t bestIdx = 0;
            float bestWeight = sourceContribs[0].second;
            for (size_t i = 1; i < sourceContribs.size(); ++i)
            {
                if (sourceContribs[i].second > bestWeight)
                {
                    bestWeight = sourceContribs[i].second;
                    bestIdx = i;
                }
            }

            if (sourceContribs.size() == 1 || bestWeight >= 0.35f)
            {
                const Ref<SkeletalAnimation> &eventAnimation = sourceContribs[bestIdx].first;
                if (eventAnimation)
                {
                    runtime.eventSourceAnimation = eventAnimation->handle;
                    for (uint32_t i = 0; i < static_cast<uint32_t>(eventAnimation->timelineEvents.size()); ++i)
                    {
                        const auto &evt = eventAnimation->timelineEvents[i];
                        if (CrossedNormalizedInterval(evt.normalizedTime, prevNorm, currNorm, clipWrapped, isFirstClipStep))
                        {
                            runtime.triggeredEventIndices.push_back(i);
                            runtime.firedPointNotifies.push_back(FiredAnimPointNotify{
                                evt.name,
                                evt.action,
                                evt.GetAudioHandle(),
                                evt.socketOrBoneName,
                                evt.volumeMultiplier,
                                evt.pitchVariance,
                                evt.surfaceLookup
                            });
                        }
                    }

                    if (!eventAnimation->notifyStates.empty())
                    {
                        EvaluateRangeNotifies(eventAnimation->notifyStates, prevNorm, currNorm, clipWrapped, nextActiveNotifyStates);
                    }
                }
            }
        }

        const size_t jointCount = skeleton->joints.size();
        if (runtime.localPoses.size() != jointCount)
        {
            runtime.localPoses.resize(jointCount);
            runtime.globalPoses.resize(jointCount);
            runtime.finalTransforms.resize(jointCount);
        }

        for (size_t i = 0; i < jointCount; ++i)
        {
            runtime.localPoses[i] = skeleton->joints[i].defaultTransform;
        }

        const float blendAlpha = runtime.isTransitioning && runtime.transitionDuration > 0.0001f
            ? std::clamp(runtime.transitionElapsed / runtime.transitionDuration, 0.0f, 1.0f)
            : 0.0f;

        // Precompute name-based joint channel maps per animation clip (handles differing skeleton joint orders cleanly).
        using ChannelMap = std::vector<const AnimationChannel *>;
        std::unordered_map<const SkeletalAnimation *, ChannelMap> clipChannelMaps;
        auto getChannelMap = [&](const Ref<SkeletalAnimation> &anim) -> const ChannelMap &
        {
            auto it = clipChannelMaps.find(anim.get());
            if (it != clipChannelMaps.end())
                return it->second;
            Ref<Skeleton> srcSkel;
            if (assetManager && anim->GetSkeletonHandle() != AssetHandle(0) && anim->GetSkeletonHandle() != skeleton->handle)
            {
                srcSkel = assetManager->GetAsset<Skeleton>(anim->GetSkeletonHandle());
            }
            auto [insIt, _] = clipChannelMaps.emplace(anim.get(), anim->BuildJointChannelMap(*skeleton, srcSkel.get()));
            return insIt->second;
        };

        auto evaluatePoseForJointFromContribs = [&](size_t jointIndex, const std::vector<std::pair<Ref<SkeletalAnimation>, float>> &contribs, float normTime) -> Transform
        {
            IGN_PROFILE_SCOPE_COLOR("Animator - Evaluate", tracy::Color::Red);

            const Joint &joint = skeleton->joints[jointIndex];
            glm::vec3 translation(0.0f), scale(0.0f);
            glm::quat rotationSum(0.0f, 0.0f, 0.0f, 0.0f);
            glm::quat referenceRotation = joint.defaultTransform.rotation;
            bool hasReference = false;

            for (const auto &[sampleAnimation, weight] : contribs)
            {
                float sampleTime = 0.0f;
                if (sampleAnimation->duration > 1e-6f)
                {
                    sampleTime = (normTime >= 1.0f)
                        ? sampleAnimation->duration
                        : std::fmod(std::max(0.0f, normTime) * sampleAnimation->duration, sampleAnimation->duration);
                }
                Transform pose = joint.defaultTransform;
                const ChannelMap &chMap = getChannelMap(sampleAnimation);
                if (jointIndex < chMap.size() && chMap[jointIndex] != nullptr)
                {
                    pose = chMap[jointIndex]->Calculate(sampleTime, joint.defaultTransform);
                }

                glm::quat rotation = pose.rotation;
                if (hasReference && glm::dot(referenceRotation, rotation) < 0.0f)
                    rotation = -rotation;
                else if (!hasReference)
                {
                    referenceRotation = rotation;
                    hasReference = true;
                }
                translation += pose.translation * weight;
                scale += pose.scale * weight;
                rotationSum.w += rotation.w * weight;
                rotationSum.x += rotation.x * weight;
                rotationSum.y += rotation.y * weight;
                rotationSum.z += rotation.z * weight;
            }

            if (glm::length(rotationSum) > 0.000001f)
                rotationSum = glm::normalize(rotationSum);
            else
                rotationSum = joint.defaultTransform.rotation;

            return Transform{ translation, rotationSum, scale };
        };

        // Calculate joint local poses (with transition cross-fading if active)
        {
			IGN_PROFILE_SCOPE("Animator - Calculate Joint Local Poses");

			for (size_t jointIndex = 0; jointIndex < jointCount; ++jointIndex)
			{
				Transform poseSource = evaluatePoseForJointFromContribs(jointIndex, sourceContribs, runtime.stateNormalized);
				if (runtime.isTransitioning && !targetContribs.empty())
				{
					const float targetNormTime = runtime.stateNormalized;
					Transform poseTarget = evaluatePoseForJointFromContribs(jointIndex, targetContribs, targetNormTime);

					glm::quat rotA = poseSource.rotation;
					glm::quat rotB = poseTarget.rotation;
					if (glm::dot(rotA, rotB) < 0.0f) rotB = -rotB;

					Transform blended;
					blended.translation = glm::mix(poseSource.translation, poseTarget.translation, blendAlpha);
					blended.rotation = glm::normalize(glm::slerp(rotA, rotB, blendAlpha));
					blended.scale = glm::mix(poseSource.scale, poseTarget.scale, blendAlpha);
					runtime.localPoses[jointIndex] = blended;
				}
				else
				{
					runtime.localPoses[jointIndex] = poseSource;
				}
			}
        }


        // =========================================================================
        // Step 1: Check Active Motion Flags (Root Motion & In-Place)
        // =========================================================================
        bool rootMotionActive = false;
        bool inPlaceActive = false;
        auto scanMotionFlags = [&](const std::vector<std::pair<Ref<SkeletalAnimation>, float>> &contribs)
        {
            for (const auto &[anim, weight] : contribs)
            {
                if (anim && weight > 0.001f)
                {
                    if (anim->rootMotion)
                        rootMotionActive = true;
                    if (anim->inPlace)
                        inPlaceActive = true;
                }
            }
        };
        scanMotionFlags(sourceContribs);
        if (runtime.isTransitioning && !targetContribs.empty())
            scanMotionFlags(targetContribs);
        if (rootMotionActive)
            inPlaceActive = false;

        // =========================================================================
        // Step 2: Locate the Root Joint (Parent Joint ID == -1, or animated Hips child)
        // =========================================================================
        size_t rootIndex = 0;
        for (size_t i = 0; i < jointCount; ++i)
        {
            if (skeleton->joints[i].parentJointId == -1)
            {
                rootIndex = i;
                break;
            }
        }

        auto hasTranslationChannel = [&](size_t jIdx) -> bool
        {
            for (const auto &[anim, w] : sourceContribs)
            {
                if (!anim) continue;
                const ChannelMap &chMap = getChannelMap(anim);
                if (jIdx < chMap.size() && chMap[jIdx] != nullptr && chMap[jIdx]->translationKeys.frames.size() > 1)
                    return true;
            }
            return false;
        };

        if (!hasTranslationChannel(rootIndex))
        {
            for (size_t i = 0; i < jointCount; ++i)
            {
                if (skeleton->joints[i].parentJointId == static_cast<int32_t>(rootIndex) && hasTranslationChannel(i))
                {
                    rootIndex = i;
                    break;
                }
            }
        }

        const Joint &rootJoint = skeleton->joints[rootIndex];

        // =========================================================================
        // Step 3: Helper Lambda to Sample & Blend Root Bone Pose at Any Time
        // =========================================================================
        // Evaluates the root bone transform at normalized time normTime,
        // automatically handling cross-fading if a state transition is active.
        auto getBlendedRootPose = [&](float normTime) -> Transform
        {
		    IGN_PROFILE_SCOPE_COLOR("Animator - Get Blend Pose", tracy::Color::Orange);

            Transform pSource = evaluatePoseForJointFromContribs(rootIndex, sourceContribs, normTime);
            if (runtime.isTransitioning && !targetContribs.empty())
            {
                Transform pTarget = evaluatePoseForJointFromContribs(rootIndex, targetContribs, normTime);
                glm::quat rA = pSource.rotation;
                glm::quat rB = pTarget.rotation;
                if (glm::dot(rA, rB) < 0.0f) rB = -rB;
                Transform blended;
                blended.translation = glm::mix(pSource.translation, pTarget.translation, blendAlpha);
                blended.rotation = glm::normalize(glm::slerp(rA, rB, blendAlpha));
                blended.scale = glm::mix(pSource.scale, pTarget.scale, blendAlpha);
                return blended;
            }
            return pSource;
        };

        // =========================================================================
        // Step 4: Apply Root Motion or In-Place Adjustments
        // =========================================================================
        if (inPlaceActive)
        {
			IGN_PROFILE_SCOPE_COLOR("Animator - In Place", tracy::Color::Orange);

            // --- In-Place Mode ---
            // 1. Disable entity world movement (zero root motion delta).
            // 2. Lock horizontal plane displacement (X and Z) to the starting position (t = 0.0).
            // 3. Preserve full vertical keyframe height Y (currRoot.translation.y) so the
            //    character maintains baseline standing height and jump/crouch bobbing.
            runtime.hasRootMotion = false;
            runtime.rootMotionDelta = glm::vec3(0.0f);

            Transform startRoot = getBlendedRootPose(0.0f);
            Transform currRoot = getBlendedRootPose(runtime.stateNormalized);

            runtime.localPoses[rootIndex].translation = glm::vec3(startRoot.translation.x, currRoot.translation.y, startRoot.translation.z);
        }
        else if (rootMotionActive)
        {
			IGN_PROFILE_SCOPE_COLOR("Animator - Root Motion", tracy::Color::Orange);

            // --- Root Motion Mode ---
            // 1. Enable root motion flag for Scene::UpdateAnimations to apply to Entity transform.
            // 2. Compute frame-to-frame delta of root joint translation (handling loop wrap-around).
            // 3. Extract horizontal movement (X and Z) into runtime.rootMotionDelta for entity transform.
            // 4. Lock horizontal local pose (X and Z) to starting position to prevent double-transformation,
            //    while preserving vertical height Y (currRoot.translation.y) in local pose.
            runtime.hasRootMotion = true;

            const float prevNorm = runtime.previousStateNormalized;
            const float currNorm = runtime.stateNormalized;

            glm::vec3 rawDelta(0.0f);
            glm::quat rotDelta(1.0f, 0.0f, 0.0f, 0.0f);
            if (currNorm >= prevNorm)
            {
                // Normal frame step within same loop cycle
                Transform prevRoot = getBlendedRootPose(prevNorm);
                Transform currRoot = getBlendedRootPose(currNorm);
                rawDelta = currRoot.translation - prevRoot.translation;
                rotDelta = currRoot.rotation * glm::inverse(prevRoot.rotation);
            }
            else
            {
                // Animation wrapped around loop boundary (from 1.0 back to 0.0)
                Transform prevRoot = getBlendedRootPose(prevNorm);
                Transform endRoot = getBlendedRootPose(1.0f);
                Transform startRoot = getBlendedRootPose(0.0f);
                Transform currRoot = getBlendedRootPose(currNorm);
                rawDelta = (endRoot.translation - prevRoot.translation) + (currRoot.translation - startRoot.translation);
                rotDelta = (endRoot.rotation * glm::inverse(prevRoot.rotation)) * (currRoot.rotation * glm::inverse(startRoot.rotation));
            }

            // Extract horizontal ground movement (X and Z) and yaw twist rotation delta
            runtime.rootMotionDelta = glm::vec3(rawDelta.x, 0.0f, rawDelta.z);
            auto extractYawTwist = [](const glm::quat &q) -> glm::quat
            {
                glm::quat twistY(q.w, 0.0f, q.y, 0.0f);
                const float len = glm::length(twistY);
                return (len > 1e-5f) ? (twistY / len) : glm::quat(1.0f, 0.0f, 0.0f, 0.0f);
            };
            runtime.rootMotionRotationDelta = extractYawTwist(rotDelta);

            Transform startRoot = getBlendedRootPose(0.0f);
            Transform currRoot = getBlendedRootPose(currNorm);

            // Lock horizontal local translation (X and Z) and strip accumulated yaw rotation
            // to prevent double-movement / double-rotation while keeping vertical height Y intact.
            runtime.localPoses[rootIndex].translation = glm::vec3(startRoot.translation.x, currRoot.translation.y, startRoot.translation.z);
            const glm::quat accumRot = currRoot.rotation * glm::inverse(startRoot.rotation);
            const glm::quat accumYaw = extractYawTwist(accumRot);
            runtime.localPoses[rootIndex].rotation = glm::normalize(glm::inverse(accumYaw) * runtime.localPoses[rootIndex].rotation);
        }
        else
        {
			IGN_PROFILE_SCOPE_COLOR("Animator - NO ROOT MOTION / IN PLACE", tracy::Color::Orange);

            // --- Standard Animation Mode ---
            // Root joint moves strictly as baked in keyframes; entity transform remains unaffected.
            runtime.hasRootMotion = false;
            runtime.rootMotionDelta = glm::vec3(0.0f);
            runtime.rootMotionRotationDelta = glm::quat(1.0f, 0.0f, 0.0f, 0.0f);
        }

        // --- Evaluate Additive & Override Animation Layers ---
        if (!layers.empty() && assetManager)
        {
            if (runtime.layerElapsedTimes.size() != layers.size())
                runtime.layerElapsedTimes.resize(layers.size(), 0.0f);

            for (size_t li = 0; li < layers.size(); ++li)
            {
                const AnimLayer &layer = layers[li];
                if (!layer.enabled || layer.weight <= 0.0001f || layer.clipHandle == AssetHandle(0))
                    continue;

                Ref<SkeletalAnimation> layerAnim = assetManager->GetAsset<SkeletalAnimation>(layer.clipHandle);
                if (!layerAnim || layerAnim->duration <= 0.0f)
                    continue;

                const float ticksPerSec = layerAnim->GetTicksPerSecond();
                const float durSec = layerAnim->duration / ticksPerSec;
                runtime.layerElapsedTimes[li] += deltaTime;
                if (layer.loop && durSec > 0.0f)
                    runtime.layerElapsedTimes[li] = std::fmod(runtime.layerElapsedTimes[li], durSec);
                else
                    runtime.layerElapsedTimes[li] = std::min(runtime.layerElapsedTimes[li], durSec);

                const float animTimeTicks = runtime.layerElapsedTimes[li] * ticksPerSec;
                const float w = glm::clamp(layer.weight, 0.0f, 1.0f);
                const ChannelMap &layerChMap = getChannelMap(layerAnim);

                for (size_t j = 0; j < jointCount; ++j)
                {
                    if (!layer.maskedJoints.empty() &&
                        std::find(layer.maskedJoints.begin(), layer.maskedJoints.end(), static_cast<int32_t>(j)) == layer.maskedJoints.end())
                    {
                        continue;
                    }

                    if (j >= layerChMap.size() || layerChMap[j] == nullptr)
                        continue;

                    const Transform &bindPose = skeleton->joints[j].defaultTransform;
                    const Transform sampled = layerChMap[j]->Calculate(animTimeTicks, bindPose);

                    if (layer.blendMode == AnimLayerBlendMode::Additive)
                    {
                        const glm::vec3 deltaT = sampled.translation - bindPose.translation;
                        const glm::quat deltaR = sampled.rotation * glm::inverse(bindPose.rotation);
                        const glm::vec3 deltaS = sampled.scale - bindPose.scale;
                        runtime.localPoses[j].translation += deltaT * w;
                        runtime.localPoses[j].rotation = glm::normalize(glm::slerp(glm::quat(1.0f, 0.0f, 0.0f, 0.0f), deltaR, w) * runtime.localPoses[j].rotation);
                        runtime.localPoses[j].scale += deltaS * w;
                    }
                    else
                    {
                        glm::quat targetRot = glm::normalize(sampled.rotation);
                        if (glm::dot(runtime.localPoses[j].rotation, targetRot) < 0.0f)
                            targetRot = -targetRot;
                        runtime.localPoses[j].translation = glm::mix(runtime.localPoses[j].translation, sampled.translation, w);
                        runtime.localPoses[j].rotation = glm::normalize(glm::slerp(runtime.localPoses[j].rotation, targetRot, w));
                        runtime.localPoses[j].scale = glm::mix(runtime.localPoses[j].scale, sampled.scale, w);
                    }
                }
            }
        }

        // --- Evaluate Runtime AnimationMontage ---
        runtime.triggeredMontageNotifies.clear();
        if (runtime.activeMontageHandle != AssetHandle(0) && assetManager)
        {
            if (Ref<AnimationMontage> montage = assetManager->GetAsset<AnimationMontage>(runtime.activeMontageHandle))
            {
                if (Ref<SkeletalAnimation> mAnim = assetManager->GetAsset<SkeletalAnimation>(montage->GetAnimationHandle()))
                {
                    if (mAnim->duration > 0.0f)
                    {
                        const float tps = mAnim->GetTicksPerSecond();
                        const float durSec = mAnim->duration / tps;
                        const float prevTime = runtime.montageElapsed;
                        runtime.montageElapsed += deltaTime;

                        const float mPrevNorm = durSec > 0.0f ? std::clamp(prevTime / durSec, 0.0f, 1.0f) : 0.0f;
                        const bool isFirstMontageStep = (prevTime <= 1e-6f);
                        bool mWrapped = false;
                        float mCurNorm = durSec > 0.0f ? (runtime.montageElapsed / durSec) : 0.0f;
                        bool montageFinished = false;

                        if (runtime.montageElapsed >= durSec)
                        {
                            if (runtime.montageLoop)
                            {
                                runtime.montageElapsed = std::fmod(runtime.montageElapsed, durSec);
                                mCurNorm = durSec > 0.0f ? std::clamp(runtime.montageElapsed / durSec, 0.0f, 1.0f) : 0.0f;
                                mWrapped = true;
                            }
                            else
                            {
                                mCurNorm = 1.0f;
                                montageFinished = true;
                            }
                        }
                        else
                        {
                            mCurNorm = std::clamp(mCurNorm, 0.0f, 1.0f);
                        }

                        for (const auto &cb : montage->GetNotifyCallbacks())
                        {
                            if (CrossedNormalizedInterval(cb.timestep, mPrevNorm, mCurNorm, mWrapped, isFirstMontageStep))
                            {
                                runtime.triggeredMontageNotifies.push_back(cb.callbackName);
                                runtime.firedPointNotifies.push_back(FiredAnimPointNotify{
                                    cb.callbackName,
                                    cb.actionType,
                                    cb.audioHandle,
                                    cb.socketOrBoneName,
                                    cb.volumeMultiplier,
                                    cb.pitchVariance,
                                    cb.surfaceLookup
                                });
                            }
                        }

                        if (!montageFinished && !montage->GetAnimNotifies().empty())
                        {
                            EvaluateRangeNotifies(montage->GetAnimNotifies(), mPrevNorm, mCurNorm, mWrapped, nextActiveNotifyStates);
                        }

                        if (!montageFinished && runtime.activeMontageHandle != AssetHandle(0))
                        {
                            float fadeW = runtime.montageWeight;
                            if (runtime.montageBlendIn > 0.001f && runtime.montageElapsed < runtime.montageBlendIn)
                                fadeW *= glm::clamp(runtime.montageElapsed / runtime.montageBlendIn, 0.0f, 1.0f);
                            if (!runtime.montageLoop && runtime.montageBlendOut > 0.001f && (durSec - runtime.montageElapsed) < runtime.montageBlendOut)
                                fadeW *= glm::clamp((durSec - runtime.montageElapsed) / runtime.montageBlendOut, 0.0f, 1.0f);

                            const float mTicks = runtime.montageElapsed * tps;
                            const auto &masked = montage->GetMaskedJoints();
                            const ChannelMap &mChMap = getChannelMap(mAnim);
                            for (size_t j = 0; j < jointCount; ++j)
                            {
                                if (!masked.empty() && std::find(masked.begin(), masked.end(), static_cast<int32_t>(j)) == masked.end())
                                    continue;
                                if (j >= mChMap.size() || mChMap[j] == nullptr)
                                    continue;
                                const Transform &bindPose = skeleton->joints[j].defaultTransform;
                                const Transform sampled = mChMap[j]->Calculate(mTicks, bindPose);
                                glm::quat targetRot = glm::normalize(sampled.rotation);
                                if (glm::dot(runtime.localPoses[j].rotation, targetRot) < 0.0f)
                                    targetRot = -targetRot;
                                runtime.localPoses[j].translation = glm::mix(runtime.localPoses[j].translation, sampled.translation, fadeW);
                                runtime.localPoses[j].rotation = glm::normalize(glm::slerp(runtime.localPoses[j].rotation, targetRot, fadeW));
                                runtime.localPoses[j].scale = glm::mix(runtime.localPoses[j].scale, sampled.scale, fadeW);
                            }

                            // Montage root motion extraction (respects blend weight)
                            if (mAnim->rootMotion && fadeW > 0.001f && rootIndex < mChMap.size() && mChMap[rootIndex] != nullptr)
                            {
                                const AnimationChannel *mRootCh = mChMap[rootIndex];
                                const Transform &bindRoot = skeleton->joints[rootIndex].defaultTransform;
                                auto sampleMontageRoot = [&](float normT) -> Transform
                                {
                                    const float ticks = std::clamp(normT, 0.0f, 1.0f) * mAnim->duration;
                                    return mRootCh->Calculate(ticks, bindRoot);
                                };
                                glm::vec3 rawDelta(0.0f);
                                glm::quat rawRotDelta(1.0f, 0.0f, 0.0f, 0.0f);
                                if (!mWrapped)
                                {
                                    const Transform p0 = sampleMontageRoot(mPrevNorm);
                                    const Transform p1 = sampleMontageRoot(mCurNorm);
                                    rawDelta = p1.translation - p0.translation;
                                    rawRotDelta = p1.rotation * glm::inverse(p0.rotation);
                                }
                                else
                                {
                                    const Transform p0 = sampleMontageRoot(mPrevNorm);
                                    const Transform pEnd = sampleMontageRoot(1.0f);
                                    const Transform pStart = sampleMontageRoot(0.0f);
                                    const Transform p1 = sampleMontageRoot(mCurNorm);
                                    rawDelta = (pEnd.translation - p0.translation) + (p1.translation - pStart.translation);
                                    rawRotDelta = (pEnd.rotation * glm::inverse(p0.rotation)) * (p1.rotation * glm::inverse(pStart.rotation));
                                }

                                auto extractYaw = [](const glm::quat &q) -> glm::quat
                                {
                                    glm::quat twistY(q.w, 0.0f, q.y, 0.0f);
                                    const float len = glm::length(twistY);
                                    return (len > 1e-5f) ? (twistY / len) : glm::quat(1.0f, 0.0f, 0.0f, 0.0f);
                                };

                                const glm::quat yawDelta = glm::normalize(glm::slerp(glm::quat(1.0f, 0.0f, 0.0f, 0.0f), extractYaw(rawRotDelta), fadeW));
                                runtime.hasRootMotion = true;
                                runtime.rootMotionDelta = glm::vec3(rawDelta.x, 0.0f, rawDelta.z) * fadeW;
                                runtime.rootMotionRotationDelta = yawDelta;

                                const Transform startRoot = sampleMontageRoot(0.0f);
                                const Transform currRoot = sampleMontageRoot(mCurNorm);
                                runtime.localPoses[rootIndex].translation.x = glm::mix(runtime.localPoses[rootIndex].translation.x, startRoot.translation.x, fadeW);
                                runtime.localPoses[rootIndex].translation.z = glm::mix(runtime.localPoses[rootIndex].translation.z, startRoot.translation.z, fadeW);
                                const glm::quat accumYaw = extractYaw(currRoot.rotation * glm::inverse(startRoot.rotation));
                                runtime.localPoses[rootIndex].rotation = glm::normalize(glm::slerp(glm::quat(1.0f, 0.0f, 0.0f, 0.0f), glm::inverse(accumYaw), fadeW) * runtime.localPoses[rootIndex].rotation);
                            }
                        }

                        if (montageFinished)
                        {
                            runtime.StopMontage();
                        }
                    }
                }
            }
        }

        // Diff AnimNotifyState lifecycle (Begin / Tick / End, including forced End on stop/interrupt)
        for (const auto &[prevName, prevState] : runtime.activeNotifyStates)
        {
            if (!nextActiveNotifyStates.contains(prevName))
            {
                runtime.firedNotifyStateEvents.push_back({ FiredAnimNotifyStateEvent::Phase::End, prevName, deltaTime, 1.0f });
            }
        }
        for (const auto &[curName, curState] : nextActiveNotifyStates)
        {
            if (!runtime.activeNotifyStates.contains(curName))
            {
                runtime.firedNotifyStateEvents.push_back({ FiredAnimNotifyStateEvent::Phase::Begin, curName, deltaTime, curState.normalizedProgress });
            }
            runtime.firedNotifyStateEvents.push_back({ FiredAnimNotifyStateEvent::Phase::Tick, curName, deltaTime, curState.normalizedProgress });
        }
        runtime.activeNotifyStates = std::move(nextActiveNotifyStates);

        std::vector<glm::mat4> globalMats(jointCount, glm::mat4(1.0f));
        {
			IGN_PROFILE_SCOPE_COLOR("Animator - Compute Global Pose", tracy::Color::Orange);

			// Memoized parent-first mat4 FK handles arbitrary joint ordering and non-uniform ancestor scale.
			std::vector<uint8_t> fkState(jointCount, 0); // 0 = unvisited, 1 = visiting, 2 = done
			std::function<void(size_t)> computeGlobalMat = [&](size_t i)
			{
				if (fkState[i] != 0)
					return;
				fkState[i] = 1;
				const glm::mat4 localMat = runtime.localPoses[i].GetMatrix();
				const int32_t parentId = skeleton->joints[i].parentJointId;
				if (parentId >= 0 && static_cast<size_t>(parentId) < jointCount && parentId != static_cast<int32_t>(i))
				{
					computeGlobalMat(static_cast<size_t>(parentId));
					globalMats[i] = globalMats[static_cast<size_t>(parentId)] * localMat;
				}
				else
				{
					globalMats[i] = localMat;
				}
				Transform::Decompose(globalMats[i], runtime.globalPoses[i]);
				fkState[i] = 2;
			};

			for (size_t i = 0; i < jointCount; ++i)
			{
				computeGlobalMat(i);
			}
        }

        {
			IGN_PROFILE_SCOPE_COLOR("Animator - Compute GPU Final Transform", tracy::Color::Blue2);

			// Compute GPU-ready final transforms
			for (size_t i = 0; i < jointCount; ++i)
			{
				runtime.finalTransforms[i] = globalMats[i] * skeleton->joints[i].inverseBindPose;
			}
        }


        return true;
    }
}
