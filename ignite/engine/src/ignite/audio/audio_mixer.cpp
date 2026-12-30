// Copyright (c) 2026 Evangelion Manuhutu

#include "ignite_pch.hpp"
#include "audio_mixer.hpp"

#include <nlohmann/json.hpp>
#include <algorithm>
#include <fstream>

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

        if (m_Snapshots.empty())
        {
            AudioMixerSnapshot normal;
            normal.name = "Normal";
            normal.busVolumes = { {"Master", 1.0f}, {"SFX", 1.0f}, {"Music", 1.0f}, {"Voice", 1.0f}, {"Ambient", 1.0f}, {"UI", 1.0f} };
            normal.busLowPassCutoffs = { {"Master", 22000.0f}, {"SFX", 22000.0f}, {"Music", 22000.0f}, {"Ambient", 22000.0f} };
            RegisterSnapshot(normal);

            AudioMixerSnapshot paused;
            paused.name = "Paused";
            paused.busVolumes = { {"Master", 1.0f}, {"SFX", 0.15f}, {"Music", 0.35f}, {"Voice", 0.0f}, {"Ambient", 0.25f}, {"UI", 1.0f} };
            paused.busLowPassCutoffs = { {"SFX", 900.0f}, {"Music", 1100.0f}, {"Ambient", 800.0f} };
            RegisterSnapshot(paused);

            AudioMixerSnapshot lowHp;
            lowHp.name = "LowHealth";
            lowHp.busVolumes = { {"SFX", 0.7f}, {"Music", 0.55f}, {"Ambient", 0.4f}, {"UI", 1.0f} };
            lowHp.busLowPassCutoffs = { {"SFX", 1800.0f}, {"Music", 1400.0f} };
            RegisterSnapshot(lowHp);

            AudioMixerSnapshot dialogue;
            dialogue.name = "Dialogue";
            dialogue.busVolumes = { {"SFX", 0.45f}, {"Music", 0.35f}, {"Voice", 1.0f}, {"Ambient", 0.4f}, {"UI", 1.0f} };
            dialogue.busLowPassCutoffs = { {"SFX", 22000.0f}, {"Music", 22000.0f} };
            RegisterSnapshot(dialogue);

            m_ActiveSnapshotName = "Normal";
        }
    }

    void AudioMixer::Shutdown()
    {
        for (auto &[name, bus] : m_Buses)
        {
            if (bus.lowPassDsp)
            {
                if (bus.group)
                    bus.group->removeDSP(bus.lowPassDsp);
                bus.lowPassDsp->release();
                bus.lowPassDsp = nullptr;
            }
            bus.group = nullptr;
        }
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
            if (bus.group && !bus.lowPassDsp)
            {
                if (FMOD::System *sys = FmodAudio::GetFmodSystem())
                {
                    if (sys->createDSPByType(FMOD_DSP_TYPE_LOWPASS, &bus.lowPassDsp) == FMOD_OK && bus.lowPassDsp)
                    {
                        bus.lowPassDsp->setParameterFloat(FMOD_DSP_LOWPASS_CUTOFF, bus.lowPassCutoff);
                        bus.group->addDSP(FMOD_CHANNELCONTROL_DSP_TAIL, bus.lowPassDsp);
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
        if (bus.lowPassDsp)
        {
            const float hz = std::clamp(bus.lowPassCutoff, 10.0f, 22000.0f);
            bus.lowPassDsp->setBypass(hz >= 21900.0f);
            bus.lowPassDsp->setParameterFloat(FMOD_DSP_LOWPASS_CUTOFF, hz);
        }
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

    void AudioMixer::SetBusLowPass(const std::string &name, float cutoffHz)
    {
        InitDefaultBuses();
        EnsureBus(name);
        auto &bus = m_Buses[name];
        bus.lowPassCutoff = std::clamp(cutoffHz, 10.0f, 22000.0f);
        ApplyBusToFmod(bus);
    }

    float AudioMixer::GetBusLowPass(const std::string &name) const
    {
        if (auto it = m_Buses.find(name); it != m_Buses.end())
            return it->second.lowPassCutoff;
        return 22000.0f;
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
                SetBusVolume(busName, targetVol);
            for (const auto &[busName, targetLp] : snap.busLowPassCutoffs)
                SetBusLowPass(busName, targetLp);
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

        m_TransitionStartLowPass.clear();
        m_TransitionTargetLowPass.clear();
        for (const auto &[busName, targetLp] : snap.busLowPassCutoffs)
        {
            EnsureBus(busName);
            m_TransitionStartLowPass[busName] = m_Buses[busName].lowPassCutoff;
            m_TransitionTargetLowPass[busName] = std::clamp(targetLp, 10.0f, 22000.0f);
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

        for (const auto &[busName, targetLp] : m_TransitionTargetLowPass)
        {
            const float startLp = m_TransitionStartLowPass[busName];
            const float curLp = startLp + (targetLp - startLp) * t;
            SetBusLowPass(busName, curLp);
        }

        if (t >= 1.0f)
        {
            m_Transitioning = false;
        }
    }

    bool AudioMixer::SaveToFile(const std::filesystem::path &filepath) const
    {
        try
        {
            nlohmann::json root;
            nlohmann::json buses = nlohmann::json::object();
            for (const auto &[name, b] : m_Buses)
            {
                buses[name] = {
                    { "parent", b.parentName },
                    { "volume", b.volume },
                    { "pitch", b.pitch },
                    { "lowPassCutoff", b.lowPassCutoff },
                    { "muted", b.muted }
                };
            }
            root["buses"] = std::move(buses);

            nlohmann::json snaps = nlohmann::json::object();
            for (const auto &[name, s] : m_Snapshots)
            {
                snaps[name] = {
                    { "volumes", s.busVolumes },
                    { "lowPassCutoffs", s.busLowPassCutoffs },
                    { "muted", s.busMuted }
                };
            }
            root["snapshots"] = std::move(snaps);

            std::error_code ec;
            if (filepath.has_parent_path())
                std::filesystem::create_directories(filepath.parent_path(), ec);
            std::ofstream ofs(filepath);
            if (!ofs.is_open()) return false;
            ofs << root.dump(2);
            return true;
        }
        catch (...) { return false; }
    }

    bool AudioMixer::LoadFromFile(const std::filesystem::path &filepath)
    {
        std::ifstream ifs(filepath);
        if (!ifs.is_open()) return false;
        try
        {
            InitDefaultBuses();
            const nlohmann::json root = nlohmann::json::parse(ifs);
            if (root.contains("buses") && root["buses"].is_object())
            {
                for (auto &[name, v] : root["buses"].items())
                {
                    if (!v.is_object()) continue;
                    EnsureBus(name, v.value("parent", "Master"));
                    SetBusVolume(name, v.value("volume", 1.0f));
                    SetBusPitch(name, v.value("pitch", 1.0f));
                    SetBusLowPass(name, v.value("lowPassCutoff", 22000.0f));
                    SetBusMuted(name, v.value("muted", false));
                }
            }
            if (root.contains("snapshots") && root["snapshots"].is_object())
            {
                for (auto &[name, v] : root["snapshots"].items())
                {
                    if (!v.is_object()) continue;
                    AudioMixerSnapshot snap;
                    snap.name = name;
                    if (v.contains("volumes") && v["volumes"].is_object())
                        for (auto &[bk, bv] : v["volumes"].items())
                            if (bv.is_number()) snap.busVolumes[bk] = bv.get<float>();
                    if (v.contains("lowPassCutoffs") && v["lowPassCutoffs"].is_object())
                        for (auto &[bk, bv] : v["lowPassCutoffs"].items())
                            if (bv.is_number()) snap.busLowPassCutoffs[bk] = bv.get<float>();
                    if (v.contains("muted") && v["muted"].is_object())
                        for (auto &[bk, bv] : v["muted"].items())
                            if (bv.is_boolean()) snap.busMuted[bk] = bv.get<bool>();
                    RegisterSnapshot(snap);
                }
            }
            return true;
        }
        catch (...) { return false; }
    }
}
