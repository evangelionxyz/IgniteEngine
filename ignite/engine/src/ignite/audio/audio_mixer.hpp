// Copyright (c) 2026 Evangelion Manuhutu
#pragma once
#ifndef IGN_AUDIO_MIXER_HPP
#define IGN_AUDIO_MIXER_HPP

#include "fmod_audio.hpp"
#include "ignite/core/base.hpp"

#include <filesystem>
#include <string>
#include <unordered_map>
#include <vector>

namespace ignite
{
    struct AudioBusState
    {
        std::string name;
        std::string parentName = "Master";
        float volume = 1.0f;
        float pitch = 1.0f;
        float duckGain = 1.0f;
        float lowPassCutoff = 22000.0f;
        bool muted = false;
        FMOD::ChannelGroup *group = nullptr;
        FMOD::DSP *lowPassDsp = nullptr;
    };

    struct AudioMixerSnapshot
    {
        std::string name;
        std::unordered_map<std::string, float> busVolumes;
        std::unordered_map<std::string, float> busLowPassCutoffs;
        std::unordered_map<std::string, bool> busMuted;
    };

    // FMOD Core multi-subsound bank (.fsb) container
    struct AudioBank
    {
        std::string name;
        std::filesystem::path filepath;
        FMOD::Sound *bankSound = nullptr;
        std::vector<FMOD::Sound *> subSounds;

        void Release();
    };

    class IGN_API AudioMixer
    {
    public:
        static AudioMixer &Get();

        void InitDefaultBuses();
        void Shutdown();

        void EnsureBus(const std::string &name, const std::string &parentName = "Master");
        void SetBusVolume(const std::string &name, float volume);
        float GetBusVolume(const std::string &name) const;
        void SetBusPitch(const std::string &name, float pitch);
        void SetBusMuted(const std::string &name, bool muted);
        bool IsBusMuted(const std::string &name) const;
        void SetBusDuckGain(const std::string &name, float duckGain);
        void SetBusLowPass(const std::string &name, float cutoffHz);
        float GetBusLowPass(const std::string &name) const;

        FMOD::ChannelGroup *GetBusChannelGroup(const std::string &name);
        std::vector<std::string> GetBusNames() const;

        // Named snapshots with timed linear crossfade
        void RegisterSnapshot(const AudioMixerSnapshot &snapshot);
        bool TransitionToSnapshot(const std::string &snapshotName, float blendDurationSeconds = 0.5f);
        const std::string &GetActiveSnapshotName() const { return m_ActiveSnapshotName; }

        // FMOD Core bank loading (.fsb multi-subsound banks)
        bool LoadBank(const std::string &bankName, const std::filesystem::path &filepath);
        bool UnloadBank(const std::string &bankName);
        FMOD::Channel *PlayBankSubSound(const std::string &bankName, int subSoundIndex, const std::string &busName = "SFX", float volume = 1.0f);
        int GetBankSubSoundCount(const std::string &bankName) const;

        void Update(float deltaTime);

        bool SaveToFile(const std::filesystem::path &filepath) const;
        bool LoadFromFile(const std::filesystem::path &filepath);

    private:
        AudioMixer() = default;
        void ApplyBusToFmod(AudioBusState &bus);

        std::unordered_map<std::string, AudioBusState> m_Buses;
        std::unordered_map<std::string, AudioMixerSnapshot> m_Snapshots;
        std::unordered_map<std::string, AudioBank> m_Banks;

        std::string m_ActiveSnapshotName;
        bool m_Transitioning = false;
        float m_TransitionElapsed = 0.0f;
        float m_TransitionDuration = 0.0f;
        std::unordered_map<std::string, float> m_TransitionStartVolumes;
        std::unordered_map<std::string, float> m_TransitionTargetVolumes;
        std::unordered_map<std::string, float> m_TransitionStartLowPass;
        std::unordered_map<std::string, float> m_TransitionTargetLowPass;
        bool m_DefaultBusesInitialized = false;
    };
}

#endif
