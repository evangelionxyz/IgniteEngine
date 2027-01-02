// Copyright (c) 2026 Evangelion Manuhutu

#include "ignite_pch.hpp"

#include "animation_montage.hpp"

#include "ignite/core/logger.hpp"
#include "ignite/asset/asset_manager.hpp"
#include "ignite/serializer/serializer.hpp"

namespace ignite
{
    void AnimationMontage::AddNotif(const std::string &name, float startTime, float endTime)
    {
        if (!m_Notifies.contains(name))
        {
            m_Notifies[name] = AnimNotif { startTime, endTime };
        }
    }

    void AnimationMontage::SetNotif(const std::string &name, const AnimNotif &notif)
    {
        if (m_Notifies.contains(name))
        {
            m_Notifies[name] = notif;
        }
    }

    void AnimationMontage::RemoveNotif(const std::string &name)
    {
        if (m_Notifies.contains(name))
        {
            m_Notifies.erase(name);
        }
    }

    AnimNotif AnimationMontage::GetAnimNotif(const std::string &name)
    {
        auto it = m_Notifies.find(name);
        if (it != m_Notifies.end())
        {
            return it->second;
        }
        return AnimNotif {};
    }

    void AnimationMontage::AddNotifyCallback(float timestep, AnimationTimelineEvent::Action actionType, const std::string &callbackName)
    {
        m_NotifyCallbacks.emplace_back(timestep, actionType, callbackName);
        SetDirtyFlag(true);
    }

    void AnimationMontage::RemoveNotifyCallback(size_t index)
    {
        if (index < m_NotifyCallbacks.size())
        {
            m_NotifyCallbacks.erase(m_NotifyCallbacks.begin() + static_cast<ptrdiff_t>(index));
            SetDirtyFlag(true);
        }
    }

    void AnimationMontage::SetAnimationHandle(AssetHandle animationHandle)
    {
        m_AnimationHandle = animationHandle;
    }

    void AnimationMontage::SetSkeletonHandle(AssetHandle skeletonHandle)
    {
        m_SkeletonHandle = skeletonHandle;
    }

    bool AnimationMontage::Serialize(const std::filesystem::path &filepath)
    {
        Serializer sr(filepath);
        sr.BeginMap();
        sr.BeginMap("AnimationMontage");
        sr.AddKeyValue("Version", 3);
        sr.AddKeyValue("Name", name);
        sr.AddKeyValue("AnimationHandle", static_cast<uint64_t>(m_AnimationHandle));
        sr.AddKeyValue("SkeletonHandle", static_cast<uint64_t>(m_SkeletonHandle));

        // Range-based notifies
        sr.BeginSequence("Notifies");
        for (const auto &[notifyName, notify] : m_Notifies)
        {
            sr.BeginMap();
            sr.AddKeyValue("Name", notifyName);
            sr.AddKeyValue("StartTime", notify.startTime);
            sr.AddKeyValue("EndTime", notify.endTime);
            sr.EndMap();
        }
        sr.EndSequence();

        // Timestep-based notify callbacks (v2)
        sr.BeginSequence("NotifyCallbacks");
        for (const auto &cb : m_NotifyCallbacks)
        {
            sr.BeginMap();
            sr.AddKeyValue("Timestep", cb.timestep);
            sr.AddKeyValue("ActionType", static_cast<uint32_t>(cb.actionType));
            sr.AddKeyValue("CallbackName", cb.callbackName);
            sr.AddKeyValue("AudioHandle", static_cast<uint64_t>(cb.audioHandle));
            sr.AddKeyValue("SocketOrBoneName", cb.socketOrBoneName);
            sr.AddKeyValue("VolumeMultiplier", cb.volumeMultiplier);
            sr.AddKeyValue("PitchVariance", cb.pitchVariance);
            sr.AddKeyValue("SurfaceLookup", cb.surfaceLookup);
            sr.EndMap();
        }
        sr.EndSequence();

        // Body part mask (v2)
        sr.BeginSequence("MaskedJoints");
        for (int32_t jointIdx : m_MaskedJoints)
        {
            sr.AddValue(jointIdx);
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

    Ref<AnimationMontage> AnimationMontage::Deserialize(const std::filesystem::path &filepath)
    {
        const JsonNode root = Serializer::Deserialize(filepath);
        if (!root)
        {
            return nullptr;
        }

        const JsonNode node = root["AnimationMontage"];
        if (!node)
        {
            return nullptr;
        }

        Ref<AnimationMontage> montage = CreateRef<AnimationMontage>();
        int version = 1;
        if (auto n = node["Version"]) version = n.as<int>();
        if (auto n = node["Name"]) montage->name = n.as<std::string>();
        if (auto n = node["AnimationHandle"]) montage->m_AnimationHandle = AssetHandle(n.as<uint64_t>());
        if (auto n = node["SkeletonHandle"]) montage->m_SkeletonHandle = AssetHandle(n.as<uint64_t>());

        // Range-based notifies (all versions)
        if (const JsonNode notifiesNode = node["Notifies"]; notifiesNode && notifiesNode.IsSequence())
        {
            for (const JsonNode &notifyNode : notifiesNode)
            {
                std::string notifyName;
                AnimNotif notify;

                if (auto n = notifyNode["Name"]) notifyName = n.as<std::string>();
                if (auto n = notifyNode["StartTime"]) notify.startTime = n.as<float>();
                if (auto n = notifyNode["EndTime"]) notify.endTime = n.as<float>();

                if (!notifyName.empty())
                {
                    montage->m_Notifies[notifyName] = notify;
                }
            }
        }

        // Timestep-based notify callbacks (v2+)
        if (version >= 2)
        {
            if (const JsonNode callbacksNode = node["NotifyCallbacks"]; callbacksNode && callbacksNode.IsSequence())
            {
                montage->m_NotifyCallbacks.reserve(callbacksNode.size());
                for (const JsonNode &cbNode : callbacksNode)
                {
                    AnimNotifyCallback cb;
                    if (auto n = cbNode["Timestep"]) cb.timestep = n.as<float>();
                    if (auto n = cbNode["ActionType"]) cb.actionType = static_cast<AnimationTimelineEvent::Action>(n.as<uint32_t>());
                    if (auto n = cbNode["CallbackName"]) cb.callbackName = n.as<std::string>();
                    if (auto n = cbNode["AudioHandle"]) cb.audioHandle = AssetHandle(n.as<uint64_t>());
                    if (auto n = cbNode["SocketOrBoneName"]) cb.socketOrBoneName = n.as<std::string>();
                    if (auto n = cbNode["VolumeMultiplier"]) cb.volumeMultiplier = n.as<float>();
                    if (auto n = cbNode["PitchVariance"]) cb.pitchVariance = n.as<float>();
                    if (auto n = cbNode["SurfaceLookup"]) cb.surfaceLookup = n.as<bool>();
                    montage->m_NotifyCallbacks.push_back(std::move(cb));
                }
            }

            // Body part mask (v2+)
            if (const JsonNode maskedNode = node["MaskedJoints"]; maskedNode && maskedNode.IsSequence())
            {
                montage->m_MaskedJoints.reserve(maskedNode.size());
                for (const JsonNode &jointNode : maskedNode)
                {
                    montage->m_MaskedJoints.push_back(jointNode.as<int32_t>());
                }
            }
        }

        montage->SetDirtyFlag(false);
        montage->SetReadyFlag(true);
        return montage;
    }
}
