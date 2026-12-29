// Copyright (c) 2026 Evangelion Manuhutu

#pragma once
#ifndef IGN_SKELETAL_ANIMATION_HPP
#define IGN_SKELETAL_ANIMATION_HPP

#include "ignite/asset/asset.hpp"
#include "animator/animator.hpp"
#include "keyframes.hpp"
#include "ignite/math/transform.hpp"

#include <string>
#include <unordered_map>
#include <vector>

namespace ignite
{
    class Skeleton;

    struct IGN_API AnimNotif
    {
        AnimNotif() = default;
        AnimNotif(float startTime, float endTime)
            : startTime(startTime), endTime(endTime)
        { }

        float startTime = -1.0f;
        float endTime = -1.0f;

        void OnUpdate(float currentTime)
        {
            m_InRange = currentTime >= startTime && currentTime <= endTime;
        }

        [[nodiscard]] bool IsInRange() const { return m_InRange; }

    private:
        bool m_InRange = false;
    };

    struct IGN_API ActiveAnimNotifyState
    {
        std::string name;
        float startTime = 0.0f;
        float endTime = 1.0f;
        float normalizedProgress = 0.0f;
    };

    struct IGN_API AnimationTimelineEvent
    {
        enum class Action : uint8_t { Audio, ScriptCallback };

        float normalizedTime = 0.0f;
        std::string name = "Event";
        Action action = Action::ScriptCallback;
        // Optional bone/socket attachment & variation for 3D audio notifies
        std::string socketOrBoneName;
        float volumeMultiplier = 1.0f;
        float pitchVariance = 0.0f;
        bool surfaceLookup = false;

        AnimationTimelineEvent();
        ~AnimationTimelineEvent();

        AnimationTimelineEvent(const AnimationTimelineEvent &other);
        AnimationTimelineEvent &operator=(const AnimationTimelineEvent &other);

        AnimationTimelineEvent(AnimationTimelineEvent &&other) noexcept;
        AnimationTimelineEvent &operator=(AnimationTimelineEvent &&other) noexcept;

        void SetAudioHandle(const AssetHandle &handle);
        const AssetHandle &GetAudioHandle() const { return m_AudioHandle; }

        void SetCallbackAsset(const AssetHandle &handle);
        const AssetHandle &GetCallbackAsset() const { return m_CallbackAsset; }

        const UUID &GetUUID() const { return m_UUID; }

    private:
        void UnpinAssets();

        UUID m_UUID;
        AssetHandle m_AudioHandle = AssetHandle(0);
        AssetHandle m_CallbackAsset = AssetHandle(0);
    };

    class IGN_API AnimationChannel
    {
    public:
        AnimationChannel() = default;

        // Name of the target joint (v2+ .ixanim). Enables index-independent retargeting across rigs.
        std::string jointName;

        // S * (T/S)
        Transform Calculate(float timeInTicks, const Transform& defaultTransform) const;

        Vec3Key translationKeys;
        QuatKey rotationKeys;
        Vec3Key scaleKeys;
    };

    class IGN_API SkeletalAnimation : public Asset
    {
    public:
        SkeletalAnimation() = default;

        ~SkeletalAnimation();

        std::string name;
        float duration = 0;
        float ticksPerSeconds = 1.0f;
        float timeInSeconds = 0.0f;
        bool rootMotion = false;
        bool inPlace = false;
        bool isPlaying = false;
        std::unordered_map<int, AnimationChannel> channels;
        std::vector<AnimationTimelineEvent> timelineEvents;
        std::unordered_map<std::string, AnimNotif> notifyStates;

        float GetTicksPerSecond() const { return ticksPerSeconds > 0.0f ? ticksPerSeconds : 30.0f; }
        float GetDurationSeconds() const { return duration > 0.0f ? (duration / GetTicksPerSecond()) : 0.0f; }

        // Builds a jointIndex -> AnimationChannel* lookup table for targetSkeleton.
        // Prefers jointName matching (exact, then namespace-stripped). Falls back to sourceSkeleton name map or raw index for v1 files.
        std::vector<const AnimationChannel *> BuildJointChannelMap(const Skeleton &targetSkeleton, const Skeleton *sourceSkeleton = nullptr) const;
        const AnimationChannel *FindChannelForJoint(const Skeleton &targetSkeleton, int jointIndex, const Skeleton *sourceSkeleton = nullptr) const;

        virtual bool Serialize(const std::filesystem::path &filepath) override;
        static Ref<SkeletalAnimation> Deserialize(const std::filesystem::path &filepath);

        void SetSkeletonHandle(const AssetHandle &skeletonHandle);
        const AssetHandle &GetSkeletonHandle() const { return m_SkeletonHandle; }

        static AssetType GetStaticType() { return AssetType::SkeletalAnimation; }
        virtual AssetType GetAssetType() override { return GetStaticType(); }
        virtual void CollectDependencies(std::vector<AssetHandle> &outDeps) const override
        {
            if (m_SkeletonHandle != AssetHandle(0))
                outDeps.push_back(m_SkeletonHandle);
            for (const auto &ev : timelineEvents)
            {
                if (ev.GetAudioHandle() != AssetHandle(0))
                    outDeps.push_back(ev.GetAudioHandle());
                if (ev.GetCallbackAsset() != AssetHandle(0))
                    outDeps.push_back(ev.GetCallbackAsset());
            }
        }
    
    private:
        AssetHandle m_SkeletonHandle = AssetHandle(0);
    };
}

#endif
