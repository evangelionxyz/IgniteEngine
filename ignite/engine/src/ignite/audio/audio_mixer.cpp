// Copyright (c) 2026 Evangelion Manuhutu

#include "ignite_pch.hpp"
#include "audio_mixer.hpp"

#include <algorithm>

namespace ignite
{
    void AudioBank::Release()
    {
        for (FMOD::Sound *sub : subSounds)
        {
            if (sub)
                sub->release();
        }
        subSounds.clear();
        if (bankSound)
        {
            bankSound->release();
            bankSound = nullptr;
        }
    }

    AudioMixer &AudioMixer::Get()
    {
        static AudioMixer s_Instance;
        return s_Instance;
    }

    void AudioMixer::InitDefaultBuses()
    {
        if (m_DefaultBusesInitialized)
            return;
        m_DefaultBusesInitialized = true;

        EnsureBus("Master", "");
        EnsureBus("SFX", "Master");
        EnsureBus("Music", "Master");
        EnsureBus("Voice", "Master");
        EnsureBus("Ambient", "Master");
        EnsureBus("UI", "Master");
    }

    void AudioMixer::Shutdown()
    {
        for (auto &[name, bank] : m_Banks)
            bank.Release();
        m_Banks.clear();
        m_Buses.clear();
        m_Snapshots.clear();
        m_ActiveSnapshotName.clear();
        m_Transitioning = false;
        m_DefaultBusesInitialized = false;
    }

    void AudioMixer::EnsureBus(const std::string &name, const std::string &parentName)
    {
        if (name.empty())
            return;

        auto it = m_Buses.find(name);
        if (it == m_Buses.end())
        {
            AudioBusState state;
            state.name = name;
            state.parentName = parentName;
            it = m_Buses.emplace(name, std::move(state)).first;
        }

        AudioBusState &bus = it->second;
        if (!bus.group && FmodAudio::GetFmodSystem())
        {
            if (name == "Master")
            {
                bus.group = FmodAudio::GetMasterChannel();
            }
            else
            {
                bus.group = FmodAudio::GetChannelGroup(name);
                if (!bus.group)
                    bus.group = FmodAudio::CreateChannelGroup(name);

                if (bus.group && !bus.parentName.empty())
                {
                    if (FMOD::ChannelGroup *parentGroup = GetBusChannelGroup(bus.parentName))
                    {
                        parentGroup->addGroup(bus.group);
                    }
                }
            }
            ApplyBusToFmod(bus);
        }
    }

    void AudioMixer::ApplyBusToFmod(AudioBusState &bus)
    {
        if (!bus.group)
            return;
        bus.group->setVolume(std::clamp(bus.volume * bus.duckGain, 0.0f, 4.0f));
        bus.group->setPitch(std::clamp(bus.pitch, 0.1f, 4.0f));
        bus.group->setMute(bus.muted);
    }

    void AudioMixer::SetBusVolume(const std::string &name, float volume)
    {
        InitDefaultBuses();
        EnsureBus(name);
        auto &bus = m_Buses[name];
        bus.volume = std::clamp(volume, 0.0f, 4.0f);
        ApplyBusToFmod(bus);
    }

    float AudioMixer::GetBusVolume(const std::string &name) const
    {
        if (auto it = m_Buses.find(name); it != m_Buses.end())
            return it->second.volume;
        return 1.0f;
    }

    void AudioMixer::SetBusPitch(const std::string &name, float pitch)
    {
        InitDefaultBuses();
        EnsureBus(name);
        auto &bus = m_Buses[name];
        bus.pitch = std::clamp(pitch, 0.1f, 4.0f);
        ApplyBusToFmod(bus);
    }

    void AudioMixer::SetBusMuted(const std::string &name, bool muted)
    {
        InitDefaultBuses();
        EnsureBus(name);
        auto &bus = m_Buses[name];
        bus.muted = muted;
        ApplyBusToFmod(bus);
    }

    bool AudioMixer::IsBusMuted(const std::string &name) const
    {
        if (auto it = m_Buses.find(name); it != m_Buses.end())
            return it->second.muted;
        return false;
    }

    void AudioMixer::SetBusDuckGain(const std::string &name, float duckGain)
    {
        InitDefaultBuses();
        EnsureBus(name);
        auto &bus = m_Buses[name];
        bus.duckGain = std::clamp(duckGain, 0.0f, 1.0f);
        ApplyBusToFmod(bus);
    }

    FMOD::ChannelGroup *AudioMixer::GetBusChannelGroup(const std::string &name)
    {
        InitDefaultBuses();
        if (name.empty())
            return FmodAudio::GetMasterChannel();
        EnsureBus(name);
        return m_Buses[name].group ? m_Buses[name].group : FmodAudio::GetMasterChannel();
    }

    std::vector<std::string> AudioMixer::GetBusNames() const
    {
        std::vector<std::string> names;
        names.reserve(m_Buses.size());
        for (const auto &[k, v] : m_Buses)
            names.push_back(k);
        std::sort(names.begin(), names.end());
        return names;
    }

    void AudioMixer::RegisterSnapshot(const AudioMixerSnapshot &snapshot)
    {
        if (snapshot.name.empty())
            return;
        m_Snapshots[snapshot.name] = snapshot;
    }

    bool AudioMixer::TransitionToSnapshot(const std::string &snapshotName, float blendDurationSeconds)
    {
        InitDefaultBuses();
        auto it = m_Snapshots.find(snapshotName);
        if (it == m_Snapshots.end())
            return false;

        const AudioMixerSnapshot &snap = it->second;
        m_ActiveSnapshotName = snapshotName;

        for (const auto &[busName, muted] : snap.busMuted)
        {
            SetBusMuted(busName, muted);
        }

        if (blendDurationSeconds <= 0.0001f)
        {
            m_Transitioning = false;
            for (const auto &[busName, targetVol] : snap.busVolumes)
            {
                SetBusVolume(busName, targetVol);
            }
            return true;
        }

        m_TransitionStartVolumes.clear();
        m_TransitionTargetVolumes.clear();
        for (const auto &[busName, targetVol] : snap.busVolumes)
        {
            EnsureBus(busName);
            m_TransitionStartVolumes[busName] = m_Buses[busName].volume;
            m_TransitionTargetVolumes[busName] = std::clamp(targetVol, 0.0f, 4.0f);
        }

        m_TransitionElapsed = 0.0f;
        m_TransitionDuration = blendDurationSeconds;
        m_Transitioning = true;
        return true;
    }

    bool AudioMixer::LoadBank(const std::string &bankName, const std::filesystem::path &filepath)
    {
        FMOD::System *sys = FmodAudio::GetFmodSystem();
        if (!sys || bankName.empty())
            return false;

        UnloadBank(bankName);

        FMOD::Sound *bankSound = nullptr;
        if (sys->createSound(filepath.generic_string().c_str(), FMOD_CREATESTREAM | FMOD_DEFAULT, nullptr, &bankSound) != FMOD_OK || !bankSound)
            return false;

        AudioBank bank;
        bank.name = bankName;
        bank.filepath = filepath;
        bank.bankSound = bankSound;

        int numSubs = 0;
        if (bankSound->getNumSubSounds(&numSubs) == FMOD_OK && numSubs > 0)
        {
            bank.subSounds.resize(static_cast<size_t>(numSubs), nullptr);
            for (int i = 0; i < numSubs; ++i)
            {
                bankSound->getSubSound(i, &bank.subSounds[static_cast<size_t>(i)]);
            }
        }

        m_Banks[bankName] = std::move(bank);
        return true;
    }

    bool AudioMixer::UnloadBank(const std::string &bankName)
    {
        auto it = m_Banks.find(bankName);
        if (it == m_Banks.end())
            return false;
        it->second.Release();
        m_Banks.erase(it);
        return true;
    }

    FMOD::Channel *AudioMixer::PlayBankSubSound(const std::string &bankName, int subSoundIndex, const std::string &busName, float volume)
    {
        FMOD::System *sys = FmodAudio::GetFmodSystem();
        auto it = m_Banks.find(bankName);
        if (!sys || it == m_Banks.end())
            return nullptr;

        FMOD::Sound *snd = nullptr;
        if (!it->second.subSounds.empty())
        {
            if (subSoundIndex < 0 || subSoundIndex >= static_cast<int>(it->second.subSounds.size()))
                return nullptr;
            snd = it->second.subSounds[static_cast<size_t>(subSoundIndex)];
        }
        else if (subSoundIndex == 0)
        {
            snd = it->second.bankSound;
        }

        if (!snd)
            return nullptr;

        FMOD::Channel *ch = nullptr;
        FMOD::ChannelGroup *group = GetBusChannelGroup(busName);
        if (sys->playSound(snd, group, false, &ch) != FMOD_OK || !ch)
            return nullptr;
        ch->setVolume(std::clamp(volume, 0.0f, 4.0f));
        return ch;
    }

    int AudioMixer::GetBankSubSoundCount(const std::string &bankName) const
    {
        auto it = m_Banks.find(bankName);
        if (it == m_Banks.end())
            return 0;
        return it->second.subSounds.empty() ? (it->second.bankSound ? 1 : 0) : static_cast<int>(it->second.subSounds.size());
    }

    void AudioMixer::Update(float deltaTime)
    {
        if (!m_Transitioning)
            return;

        m_TransitionElapsed += std::max(0.0f, deltaTime);
        const float t = std::clamp(m_TransitionElapsed / std::max(0.0001f, m_TransitionDuration), 0.0f, 1.0f);

        for (const auto &[busName, targetVol] : m_TransitionTargetVolumes)
        {
            const float startVol = m_TransitionStartVolumes[busName];
            const float curVol = startVol + (targetVol - startVol) * t;
            SetBusVolume(busName, curVol);
        }

        if (t >= 1.0f)
        {
            m_Transitioning = false;
        }
    }
}
