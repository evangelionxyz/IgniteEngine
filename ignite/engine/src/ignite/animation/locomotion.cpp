// Copyright (c) 2026 Evangelion Manuhutu

#include "ignite_pch.hpp"

#include "locomotion.hpp"

#include "ignite/core/logger.hpp"
#include "ignite/serializer/serializer.hpp"

namespace ignite
{
    bool LocomotionController::Serialize(const std::filesystem::path &filepath)
    {
        Serializer sr(filepath);
        sr.BeginMap();
        sr.BeginMap("LocomotionController");
        sr.AddKeyValue("Name", name);
        sr.AddKeyValue("SkeletonHandle", static_cast<uint64_t>(skeletonHandle));
        sr.AddKeyValue("DefaultState", defaultState);
        sr.BeginSequence("States");

        for (const LocomotionState &state : states)
        {
            sr.BeginMap();
            sr.AddKeyValue("Name", state.name);
            sr.AddKeyValue("UseBlendSpace", state.useBlendSpace);
            sr.AddKeyValue("AssetHandle", static_cast<uint64_t>(state.assetHandle));
            sr.EndMap();
        }

        sr.EndSequence();
        sr.EndMap();
        sr.EndMap();

        if (filepath.has_parent_path())
        {
            std::error_code ec;
            std::filesystem::create_directories(filepath.parent_path(), ec);
        }

        sr.Serialize();
        SetDirtyFlag(false);
        return true;
    }

    Ref<LocomotionController> LocomotionController::Deserialize(const std::filesystem::path &filepath)
    {
        const JsonNode root = Serializer::Deserialize(filepath);
        if (!root)
        {
            return nullptr;
        }

        const JsonNode node = root["LocomotionController"];
        if (!node)
        {
            return nullptr;
        }

        Ref<LocomotionController> controller = CreateRef<LocomotionController>();
        if (auto n = node["Name"]) controller->name = n.as<std::string>();
        if (auto n = node["SkeletonHandle"]) controller->skeletonHandle = AssetHandle(n.as<uint64_t>());
        if (auto n = node["DefaultState"]) controller->defaultState = n.as<std::string>();

        if (const JsonNode statesNode = node["States"]; statesNode && statesNode.IsSequence())
        {
            for (const JsonNode &stateNode : statesNode)
            {
                LocomotionState state;
                if (auto n = stateNode["Name"]) state.name = n.as<std::string>();
                if (auto n = stateNode["UseBlendSpace"]) state.useBlendSpace = n.as<bool>();
                if (auto n = stateNode["AssetHandle"]) state.assetHandle = AssetHandle(n.as<uint64_t>());
                controller->states.push_back(state);
            }
        }

        controller->SetDirtyFlag(false);
        controller->SetReadyFlag(true);
        return controller;
    }
}
