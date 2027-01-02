// Copyright (c) 2026 Evangelion Manuhutu

#include "ignite_pch.hpp"

#include "ignite/asset/asset_manager.hpp"
#include "animator_controller_2d.hpp"
#include "ignite/core/logger.hpp"
#include "ignite/serializer/serializer.hpp"


namespace ignite
{
	void AnimState2D::SetAnimationHandle(const AssetHandle &animationHandle)
	{
		m_AnimHandle = animationHandle;
	}

    AnimState2D::~AnimState2D() = default;

    void AnimatorController2D::CollectDependencies(std::vector<AssetHandle> &outDeps) const
    {
        for (const auto &state : states)
        {
            const AssetHandle animHandle = state.GetAnimationAssetHandle();
            if (animHandle != AssetHandle(0))
                outDeps.push_back(animHandle);
        }
    }

    std::string AnimatorController2D::EvaluateTransitions(const std::string &currentState, float normalizedTime) const
    {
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
                const AnimParam *param = GetParam(cond.paramName);
                if (!anim_utils::EvalCondition(cond, param))
                {
                    allPass = false;
                    break;
                }
            }

            if (allPass)
                return tr.toState;
        }

        return {};
    }

    AnimState2D *AnimatorController2D::FindState(const std::string &name)
    {
        auto it = std::find_if(states.begin(), states.end(), [&name](const AnimState2D &s) { return s.name == name; });
        return it != states.end() ? &(*it) : nullptr;
    }

    const AnimState2D *AnimatorController2D::FindState(const std::string &name) const
    {
        auto it = std::find_if(states.begin(), states.end(), [&name](const AnimState2D &s) { return s.name == name; });
        return it != states.end() ? &(*it) : nullptr;
    }

    // -----------------------------------------------------------------------
    // Serialize
    // -----------------------------------------------------------------------
    bool AnimatorController2D::Serialize(const std::filesystem::path &filepath)
    {
        Serializer sr(filepath);
        sr.BeginMap();
        sr.BeginMap("AnimatorController2D");
        sr.AddKeyValue("DefaultState", defaultState);

        // States
        sr.BeginSequence("States");
        for (const auto &s : states)
        {
            sr.BeginMap();
            sr.AddKeyValue("Name", s.name);
            sr.AddKeyValue("AnimHandle", static_cast<uint64_t>(s.GetAnimationAssetHandle()));
            sr.AddKeyValue("EditorPos", s.editorPos);
            sr.EndMap();
        }
        sr.EndSequence();

        // Params
        sr.BeginSequence("Params");
        for (const auto &[paramName, p] : params)
        {
            sr.BeginMap();
            sr.AddKeyValue("Name", p.name);
            sr.AddKeyValue("Type", anim_utils::ParamTypeToStr(p.type));
            switch (p.type)
            {
            case AnimParam::Type::Float:  sr.AddKeyValue("Value", p.floatVal); break;
            case AnimParam::Type::Int:    sr.AddKeyValue("Value", p.intVal);   break;
            case AnimParam::Type::Bool:   sr.AddKeyValue("Value", p.boolVal);  break;
            case AnimParam::Type::String: sr.AddKeyValue("Value", p.strVal);   break;
            default: break;
            }
            sr.EndMap();
        }
        sr.EndSequence();

        // Transitions
        sr.BeginSequence("Transitions");
        for (const auto &tr : transitions)
        {
            sr.BeginMap();
            sr.AddKeyValue("From", tr.fromState);
            sr.AddKeyValue("To", tr.toState);
            sr.AddKeyValue("HasExitTime", tr.hasExitTime);
            sr.AddKeyValue("ExitTime", tr.exitTime);

            sr.BeginSequence("Conditions");
            for (const auto &cond : tr.conditions)
            {
                sr.BeginMap();
                sr.AddKeyValue("Param", cond.paramName);
                sr.AddKeyValue("Op", anim_utils::OpToStr(cond.op));

                // Find param type for threshold serialization
                const AnimParam *param = GetParam(cond.paramName);
                if (param)
                {
                    switch (param->type)
                    {
                    case AnimParam::Type::Float:  sr.AddKeyValue("Threshold", cond.floatThreshold); break;
                    case AnimParam::Type::Int:    sr.AddKeyValue("Threshold", cond.intThreshold);   break;
                    case AnimParam::Type::Bool:   sr.AddKeyValue("Threshold", cond.boolThreshold);  break;
                    case AnimParam::Type::String: sr.AddKeyValue("Threshold", cond.strThreshold);   break;
                    default: break;
                    }
                }
                else
                {
                    sr.AddKeyValue("Threshold", cond.floatThreshold);
                }

                sr.EndMap();
            }
            sr.EndSequence();
            sr.EndMap();
        }
        sr.EndSequence();

        sr.EndMap(); // AnimatorController2D
        sr.EndMap(); // root

        const bool ok = sr.SerializeBinary(AssetType::AnimatorController2D, handle, 1, true);
        if (!ok)
        {
            LOG_ERROR("[AnimCtrl2D] Failed to serialize to {}", filepath.string());
            return false;
        }
        SetDirtyFlag(false);
        LOG_INFO("[AnimCtrl2D] Serialized to {}", filepath.string());
        return true;
    }

    // -----------------------------------------------------------------------
    // Deserialize
    // -----------------------------------------------------------------------
    Ref<AnimatorController2D> AnimatorController2D::Deserialize(const std::filesystem::path &filepath)
    {
        const JsonNode root = Serializer::Deserialize(filepath);
        if (!root)
        {
            return nullptr;
        }

        const JsonNode node = root["AnimatorController2D"];
        if (!node)
            return nullptr;

        auto ctrl = CreateRef<AnimatorController2D>();

        if (auto n = node["DefaultState"]) ctrl->defaultState = n.as<std::string>();

        // States
        if (const JsonNode statesNode = node["States"]; statesNode && statesNode.IsSequence())
        {
            for (const JsonNode &sn : statesNode)
            {
                AnimState2D &s = ctrl->states.emplace_back();
                if (auto n = sn["Name"])       s.name       = n.as<std::string>();
                if (auto n = sn["AnimHandle"]) s.SetAnimationHandle(AssetHandle(n.as<uint64_t>()));
                if (auto n = sn["EditorPos"]; n && n.IsSequence() && n.size() == 2)
                    s.editorPos = { n[0].as<float>(), n[1].as<float>() };
            }
        }

        // Params
        if (const JsonNode paramsNode = node["Params"]; paramsNode && paramsNode.IsSequence())
        {
            for (const JsonNode &pn : paramsNode)
            {
                AnimParam p;
                if (auto n = pn["Name"]) p.name = n.as<std::string>();
                if (auto n = pn["Type"]) p.type = anim_utils::StrToParamType(n.as<std::string>());
                if (auto n = pn["Value"])
                {
                    switch (p.type)
                    {
                    case AnimParam::Type::Float:  p.floatVal = n.as<float>();       break;
                    case AnimParam::Type::Int:    p.intVal   = n.as<int>();         break;
                    case AnimParam::Type::Bool:   p.boolVal  = n.as<bool>();        break;
                    case AnimParam::Type::String: p.strVal   = n.as<std::string>(); break;
                    default: break;
                    }
                }
                ctrl->params.emplace(p.name, p);
            }
        }

        // Transitions
        if (const JsonNode transNode = node["Transitions"]; transNode && transNode.IsSequence())
        {
            for (const JsonNode &tn : transNode)
            {
                AnimTransition tr;
                if (auto n = tn["From"])        tr.fromState    = n.as<std::string>();
                if (auto n = tn["To"])          tr.toState      = n.as<std::string>();
                if (auto n = tn["HasExitTime"]) tr.hasExitTime  = n.as<bool>();
                if (auto n = tn["ExitTime"])    tr.exitTime     = n.as<float>();

                if (const JsonNode condsNode = tn["Conditions"]; condsNode && condsNode.IsSequence())
                {
                    for (const JsonNode &cn : condsNode)
                    {
                        AnimCondition cond;
                        if (auto n = cn["Param"]) cond.paramName = n.as<std::string>();
                        if (auto n = cn["Op"])    cond.op        = anim_utils::StrToOp(n.as<std::string>());

                        // determine param type from the controller params list
                        const AnimParam *param = ctrl->GetParam(cond.paramName);
                        if (auto n = cn["Threshold"])
                        {
                            if (param)
                            {
                                switch (param->type)
                                {
                                case AnimParam::Type::Float:  cond.floatThreshold = n.as<float>();       break;
                                case AnimParam::Type::Int:    cond.intThreshold   = n.as<int>();         break;
                                case AnimParam::Type::Bool:   cond.boolThreshold  = n.as<bool>();        break;
                                case AnimParam::Type::String: cond.strThreshold   = n.as<std::string>(); break;
                                default: break;
                                }
                            }
                            else
                            {
                                cond.floatThreshold = n.as<float>(0.0f);
                            }
                        }

                        tr.conditions.push_back(cond);
                    }
                }

                ctrl->transitions.push_back(tr);
            }
        }

        ctrl->SetDirtyFlag(false);
        ctrl->SetReadyFlag(true);
        return ctrl;
    }

    Ref<AnimatorController2D> AnimatorController2D::Create()
    {
        auto ctrl = CreateRef<AnimatorController2D>();
        ctrl->SetReadyFlag(true);
        return ctrl;
    }
}
