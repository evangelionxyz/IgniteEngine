// Copyright (c) 2026 Evangelion Manuhutu

#include "ignite_pch.hpp"

#include "skeletal_animation.hpp"
#include "skeleton.hpp"
#include "ignite/asset/asset_manager.hpp"
#include "ignite/serializer/binary_serializer.hpp"
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtx/quaternion.hpp>

namespace ignite
{
    namespace
    {
        std::string StripRigNamespacePrefix(const std::string &name)
        {
            const size_t colonPos = name.find_last_of(':');
            const size_t pipePos = name.find_last_of('|');
            size_t cut = std::string::npos;
            if (colonPos != std::string::npos && pipePos != std::string::npos)
                cut = std::max(colonPos, pipePos);
            else if (colonPos != std::string::npos)
                cut = colonPos;
            else if (pipePos != std::string::npos)
                cut = pipePos;

            return (cut != std::string::npos && cut + 1 < name.size())
                ? name.substr(cut + 1)
                : name;
        }
    }
    Transform AnimationChannel::Calculate(float timeInTicks, const Transform& defaultTransform) const
    {
        Transform tr;
        tr.translation = translationKeys.frames.empty()
            ? defaultTransform.translation : translationKeys.InterpolateTranslation(timeInTicks);

        tr.rotation = rotationKeys.frames.empty()
            ? defaultTransform.rotation : rotationKeys.InterpolateRotation(timeInTicks);

        tr.scale = scaleKeys.frames.empty()
            ? defaultTransform.scale : scaleKeys.InterpolateScaling(timeInTicks);

        return tr;
    }

    AnimationTimelineEvent::AnimationTimelineEvent() = default;

    AnimationTimelineEvent::~AnimationTimelineEvent() = default;

    void AnimationTimelineEvent::UnpinAssets()
    {
    }

    AnimationTimelineEvent::AnimationTimelineEvent(const AnimationTimelineEvent &other)
        : normalizedTime(other.normalizedTime)
        , name(other.name)
        , action(other.action)
        , socketOrBoneName(other.socketOrBoneName)
        , volumeMultiplier(other.volumeMultiplier)
        , pitchVariance(other.pitchVariance)
        , surfaceLookup(other.surfaceLookup)
    {
        SetAudioHandle(other.m_AudioHandle);
        SetCallbackAsset(other.m_CallbackAsset);
    }

    AnimationTimelineEvent &AnimationTimelineEvent::operator=(const AnimationTimelineEvent &other)
    {
        if (this != &other)
        {
            normalizedTime = other.normalizedTime;
            name = other.name;
            action = other.action;
            socketOrBoneName = other.socketOrBoneName;
            volumeMultiplier = other.volumeMultiplier;
            pitchVariance = other.pitchVariance;
            surfaceLookup = other.surfaceLookup;
            SetAudioHandle(other.m_AudioHandle);
            SetCallbackAsset(other.m_CallbackAsset);
        }
        return *this;
    }

    AnimationTimelineEvent::AnimationTimelineEvent(AnimationTimelineEvent &&other) noexcept
        : normalizedTime(other.normalizedTime)
        , name(std::move(other.name))
        , action(other.action)
        , socketOrBoneName(std::move(other.socketOrBoneName))
        , volumeMultiplier(other.volumeMultiplier)
        , pitchVariance(other.pitchVariance)
        , surfaceLookup(other.surfaceLookup)
        , m_UUID(other.m_UUID)
        , m_AudioHandle(other.m_AudioHandle)
        , m_CallbackAsset(other.m_CallbackAsset)
    {
        other.m_AudioHandle = AssetHandle(0);
        other.m_CallbackAsset = AssetHandle(0);
    }

    AnimationTimelineEvent &AnimationTimelineEvent::operator=(AnimationTimelineEvent &&other) noexcept
    {
        if (this != &other)
        {
            normalizedTime = other.normalizedTime;
            name = std::move(other.name);
            action = other.action;
            socketOrBoneName = std::move(other.socketOrBoneName);
            volumeMultiplier = other.volumeMultiplier;
            pitchVariance = other.pitchVariance;
            surfaceLookup = other.surfaceLookup;
            m_UUID = other.m_UUID;
            m_AudioHandle = other.m_AudioHandle;
            m_CallbackAsset = other.m_CallbackAsset;
            other.m_AudioHandle = AssetHandle(0);
            other.m_CallbackAsset = AssetHandle(0);
        }
        return *this;
    }

    void AnimationTimelineEvent::SetAudioHandle(const AssetHandle &handle)
    {
        m_AudioHandle = handle;
    }

    void AnimationTimelineEvent::SetCallbackAsset(const AssetHandle &handle)
    {
        m_CallbackAsset = handle;
    }

	SkeletalAnimation::~SkeletalAnimation() = default;

	bool SkeletalAnimation::Serialize(const std::filesystem::path &filepath)
    {
        BinarySerializer::SerializeSkeletalAnimation(this, filepath);
        SetDirtyFlag(false);
        return true;
    }

    Ref<SkeletalAnimation> SkeletalAnimation::Deserialize(const std::filesystem::path &filepath)
	{
        return BinarySerializer::DeserializeSkeletalAnimation(filepath);
	}

    void SkeletalAnimation::SetSkeletonHandle(const AssetHandle &skeletonHandle)
    {
        m_SkeletonHandle = skeletonHandle;
    }

    std::vector<const AnimationChannel *> SkeletalAnimation::BuildJointChannelMap(const Skeleton &targetSkeleton, const Skeleton *sourceSkeleton) const
    {
        const size_t jointCount = targetSkeleton.joints.size();
        std::vector<const AnimationChannel *> result(jointCount, nullptr);
        if (jointCount == 0 || channels.empty())
            return result;

        bool hasJointNames = false;
        std::unordered_map<std::string, const AnimationChannel *> exactByName;
        std::unordered_map<std::string, const AnimationChannel *> strippedByName;
        exactByName.reserve(channels.size());
        strippedByName.reserve(channels.size());

        for (const auto &[chId, ch] : channels)
        {
            if (!ch.jointName.empty())
            {
                hasJointNames = true;
                exactByName.emplace(ch.jointName, &ch);
                strippedByName.emplace(StripRigNamespacePrefix(ch.jointName), &ch);
            }
            else if (sourceSkeleton && sourceSkeleton != &targetSkeleton &&
                     chId >= 0 && static_cast<size_t>(chId) < sourceSkeleton->joints.size())
            {
                const std::string &srcName = sourceSkeleton->joints[static_cast<size_t>(chId)].name;
                if (!srcName.empty())
                {
                    exactByName.emplace(srcName, &ch);
                    strippedByName.emplace(StripRigNamespacePrefix(srcName), &ch);
                }
            }
        }

        if (hasJointNames || (sourceSkeleton && sourceSkeleton != &targetSkeleton && !exactByName.empty()))
        {
            for (size_t i = 0; i < jointCount; ++i)
            {
                const std::string &jName = targetSkeleton.joints[i].name;
                if (auto it = exactByName.find(jName); it != exactByName.end())
                {
                    result[i] = it->second;
                    continue;
                }
                const std::string stripped = StripRigNamespacePrefix(jName);
                if (auto it = strippedByName.find(stripped); it != strippedByName.end())
                {
                    result[i] = it->second;
                }
            }
            return result;
        }

        // Legacy v1 fallback when channels have no jointName and no distinct sourceSkeleton is known.
        for (size_t i = 0; i < jointCount; ++i)
        {
            if (auto it = channels.find(targetSkeleton.joints[i].id); it != channels.end())
                result[i] = &it->second;
            else if (auto itIdx = channels.find(static_cast<int>(i)); itIdx != channels.end())
                result[i] = &itIdx->second;
        }
        return result;
    }

    const AnimationChannel *SkeletalAnimation::FindChannelForJoint(const Skeleton &targetSkeleton, int jointIndex, const Skeleton *sourceSkeleton) const
    {
        if (jointIndex < 0 || static_cast<size_t>(jointIndex) >= targetSkeleton.joints.size())
            return nullptr;

        const std::string &targetName = targetSkeleton.joints[static_cast<size_t>(jointIndex)].name;
        const std::string targetStripped = StripRigNamespacePrefix(targetName);

        bool hasJointNames = false;
        const AnimationChannel *strippedMatch = nullptr;

        for (const auto &[chId, ch] : channels)
        {
            if (!ch.jointName.empty())
            {
                hasJointNames = true;
                if (ch.jointName == targetName)
                    return &ch;
                if (!strippedMatch && StripRigNamespacePrefix(ch.jointName) == targetStripped)
                    strippedMatch = &ch;
            }
            else if (sourceSkeleton && sourceSkeleton != &targetSkeleton &&
                     chId >= 0 && static_cast<size_t>(chId) < sourceSkeleton->joints.size())
            {
                const std::string &srcName = sourceSkeleton->joints[static_cast<size_t>(chId)].name;
                if (srcName == targetName)
                    return &ch;
                if (!strippedMatch && StripRigNamespacePrefix(srcName) == targetStripped)
                    strippedMatch = &ch;
            }
        }

        if (strippedMatch)
            return strippedMatch;
        if (hasJointNames || (sourceSkeleton && sourceSkeleton != &targetSkeleton))
            return nullptr;

        if (auto it = channels.find(targetSkeleton.joints[static_cast<size_t>(jointIndex)].id); it != channels.end())
            return &it->second;
        if (auto it = channels.find(jointIndex); it != channels.end())
            return &it->second;
        return nullptr;
    }
}
