// Copyright (c) 2026 Evangelion Manuhutu

#pragma once
#ifndef IGN_SOUND_CUE_HPP
#define IGN_SOUND_CUE_HPP

#include "fmod_audio.hpp"
#include "fmod_sound.hpp"
#include "fmod_dsp.hpp"
#include "ignite/asset/asset.hpp"

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace ignite
{
    enum class SoundCuePlayMode : uint8_t
    {
        Random = 0,
        Shuffle,
        Weighted,
        Sequence,
        SimultaneousMix
    };

    struct SoundCueEntry
    {
        AssetHandle audioHandle = AssetHandle(0);
        Ref<FmodSound> sound;
        float weight = 1.0f;
        float volumeScale = 1.0f;
        float pitchScale = 1.0f;
    };

    class IGN_API SoundCue : public Asset
    {
    public:
        SoundCue();
        ~SoundCue() override = default;

        void AddSound(const std::filesystem::path &filepath);
        void AddSound(Ref<FmodSound> sound, float weight = 1.0f, float volumeScale = 1.0f, float pitchScale = 1.0f);
        void AddSoundHandle(AssetHandle handle, float weight = 1.0f, float volumeScale = 1.0f, float pitchScale = 1.0f);
        void ClearSounds();

        void AddDSP(Ref<FmodDsp> dsp);

        // Selects next entry index based on playMode (returns -1 if empty).
        // Optionally accepts a caller RNG state for deterministic tests.
        int32_t SelectNextEntryIndex(uint32_t *rngState = nullptr);

        // Plays according to playMode, applying pitch/volume variance, cooldown & concurrency limits.
        FMOD::Channel *Play(
            float currentTimeSeconds = 0.0f,
            FMOD::ChannelGroup *busOverride = nullptr,
            const glm::vec3 *worldPos = nullptr,
            const glm::vec3 *worldVel = nullptr);

        void StopAll();
        size_t GetActiveVoiceCount();

        bool Serialize(const std::filesystem::path &filepath) override;
        static Ref<SoundCue> Deserialize(const std::filesystem::path &filepath);

        static Ref<SoundCue> Create();
        static AssetType GetStaticType() { return AssetType::SoundCue; }
        AssetType GetAssetType() override { return GetStaticType(); }
        void CollectDependencies(std::vector<AssetHandle> &outDeps) const override
        {
            for (const auto &entry : entries)
            {
                if (entry.audioHandle != AssetHandle(0))
                    outDeps.push_back(entry.audioHandle);
            }
        }

        SoundCuePlayMode playMode = SoundCuePlayMode::Random;
        std::string mixerBus = "SFX";

        float volumeMin = 1.0f;
        float volumeMax = 1.0f;
        float pitchMin = 1.0f;
        float pitchMax = 1.0f;
        float cooldownSeconds = 0.0f;
        uint32_t maxConcurrency = 8;

        bool spatial = false;
        float minDistance = 1.0f;
        float maxDistance = 50.0f;

        std::vector<SoundCueEntry> entries;
        std::vector<Ref<FmodSound>> sounds; // Legacy compatibility mirror
        std::vector<Ref<FmodDsp>> dsps;
        FMOD::Channel *channel = nullptr;

    private:
        float SampleRange(float minVal, float maxVal, uint32_t &rng);
        static uint32_t NextRandom(uint32_t &state);

        std::vector<int32_t> m_ShuffleBag;
        size_t m_SequenceCursor = 0;
        uint32_t m_RngState = 0x9E3779B9u;
        float m_LastPlayTime = -1e6f;
        std::vector<FMOD::Channel *> m_ActiveChannels;
    };
}

#endif
