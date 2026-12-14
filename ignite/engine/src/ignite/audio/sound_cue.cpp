// Copyright (c) 2026 Evangelion Manuhutu

#include "ignite_pch.hpp"
#include "sound_cue.hpp"
#include "audio_mixer.hpp"
#include "ignite/asset/asset_manager.hpp"

#include <yaml-cpp/yaml.h>
#include <algorithm>
#include <fstream>
#include <numeric>

namespace ignite
{
    SoundCue::SoundCue()
        : channel(nullptr)
    {
    }

    uint32_t SoundCue::NextRandom(uint32_t &state)
    {
        if (state == 0)
            state = 0x9E3779B9u;
        state ^= state << 13;
        state ^= state >> 17;
        state ^= state << 5;
        return state;
    }

    float SoundCue::SampleRange(float minVal, float maxVal, uint32_t &rng)
    {
        if (maxVal <= minVal)
            return minVal;
        const float t = static_cast<float>(NextRandom(rng) & 0x00FFFFFFu) / static_cast<float>(0x01000000u);
        return minVal + (maxVal - minVal) * t;
    }

    void SoundCue::AddSound(const std::filesystem::path &filepath)
    {
        if (Ref<FmodSound> snd = FmodSound::Create(filepath.stem().string(), filepath.generic_string()))
        {
            AddSound(snd);
        }
    }

    void SoundCue::AddSound(Ref<FmodSound> sound, float weight, float volumeScale, float pitchScale)
    {
        if (!sound)
            return;

        SoundCueEntry entry;
        entry.audioHandle = sound->handle;
        entry.sound = sound;
        entry.weight = std::max(0.001f, weight);
        entry.volumeScale = std::max(0.0f, volumeScale);
        entry.pitchScale = std::max(0.01f, pitchScale);
        entries.push_back(std::move(entry));
        sounds.push_back(std::move(sound));
        m_ShuffleBag.clear();
    }

    void SoundCue::AddSoundHandle(AssetHandle handle, float weight, float volumeScale, float pitchScale)
    {
        SoundCueEntry entry;
        entry.audioHandle = handle;
        entry.weight = std::max(0.001f, weight);
        entry.volumeScale = std::max(0.0f, volumeScale);
        entry.pitchScale = std::max(0.01f, pitchScale);
        entries.push_back(std::move(entry));
        m_ShuffleBag.clear();
    }

    void SoundCue::ClearSounds()
    {
        entries.clear();
        sounds.clear();
        m_ShuffleBag.clear();
        m_SequenceCursor = 0;
    }

    void SoundCue::AddDSP(Ref<FmodDsp> dsp)
    {
        if (dsp)
        {
            dsps.push_back(std::move(dsp));
        }
    }

    int32_t SoundCue::SelectNextEntryIndex(uint32_t *rngState)
    {
        if (entries.empty())
            return -1;

        uint32_t &rng = rngState ? *rngState : m_RngState;
        const size_t count = entries.size();

        switch (playMode)
        {
            case SoundCuePlayMode::Sequence:
            {
                const int32_t idx = static_cast<int32_t>(m_SequenceCursor % count);
                m_SequenceCursor = (m_SequenceCursor + 1) % count;
                return idx;
            }
            case SoundCuePlayMode::Shuffle:
            {
                if (m_ShuffleBag.empty())
                {
                    m_ShuffleBag.resize(count);
                    std::iota(m_ShuffleBag.begin(), m_ShuffleBag.end(), 0);
                    // Fisher-Yates shuffle
                    for (size_t i = count - 1; i > 0; --i)
                    {
                        const size_t j = static_cast<size_t>(NextRandom(rng) % (i + 1));
                        std::swap(m_ShuffleBag[i], m_ShuffleBag[j]);
                    }
                }
                const int32_t idx = m_ShuffleBag.back();
                m_ShuffleBag.pop_back();
                return idx;
            }
            case SoundCuePlayMode::Weighted:
            {
                float totalWeight = 0.0f;
                for (const auto &e : entries)
                    totalWeight += std::max(0.0001f, e.weight);
                float r = SampleRange(0.0f, totalWeight, rng);
                for (size_t i = 0; i < count; ++i)
                {
                    r -= std::max(0.0001f, entries[i].weight);
                    if (r <= 0.0f)
                        return static_cast<int32_t>(i);
                }
                return static_cast<int32_t>(count - 1);
            }
            case SoundCuePlayMode::Random:
            case SoundCuePlayMode::SimultaneousMix:
            default:
            {
                return static_cast<int32_t>(NextRandom(rng) % count);
            }
        }
    }

    size_t SoundCue::GetActiveVoiceCount()
    {
        std::erase_if(m_ActiveChannels, [](FMOD::Channel *ch)
        {
            if (!ch) return true;
            bool playing = false;
            return ch->isPlaying(&playing) != FMOD_OK || !playing;
        });
        return m_ActiveChannels.size();
    }

    FMOD::Channel *SoundCue::Play(
        float currentTimeSeconds,
        FMOD::ChannelGroup *busOverride,
        const glm::vec3 *worldPos,
        const glm::vec3 *worldVel)
    {
        if (entries.empty())
            return nullptr;

        if (cooldownSeconds > 0.0f && (currentTimeSeconds - m_LastPlayTime) < cooldownSeconds)
            return nullptr;

        if (maxConcurrency > 0 && GetActiveVoiceCount() >= maxConcurrency)
            return nullptr;

        FMOD::System *fmodSystem = FmodAudio::GetFmodSystem();
        if (!fmodSystem)
            return nullptr;

        FMOD::ChannelGroup *targetBus = busOverride
            ? busOverride
            : AudioMixer::Get().GetBusChannelGroup(mixerBus);

        auto playEntry = [&](SoundCueEntry &entry) -> FMOD::Channel *
        {
            if (!entry.sound && entry.audioHandle != AssetHandle(0))
            {
                if (auto *am = AssetManager::GetInstance())
                {
                    entry.sound = am->GetAsset<FmodSound>(entry.audioHandle);
                }
            }
            if (!entry.sound || !entry.sound->GetFmodSound())
                return nullptr;

            FMOD::Channel *ch = nullptr;
            if (fmodSystem->playSound(entry.sound->GetFmodSound(), targetBus, true, &ch) != FMOD_OK || !ch)
                return nullptr;

            const float vol = std::clamp(SampleRange(volumeMin, volumeMax, m_RngState) * entry.volumeScale, 0.0f, 4.0f);
            const float pit = std::clamp(SampleRange(pitchMin, pitchMax, m_RngState) * entry.pitchScale, 0.05f, 8.0f);
            ch->setVolume(vol);
            ch->setPitch(pit);

            if (spatial && worldPos)
            {
                ch->setMode(FMOD_3D | FMOD_3D_INVERSEROLLOFF);
                ch->set3DMinMaxDistance(std::max(0.01f, minDistance), std::max(minDistance + 0.01f, maxDistance));
                const FMOD_VECTOR pos{ worldPos->x, worldPos->y, worldPos->z };
                const FMOD_VECTOR vel = worldVel ? FMOD_VECTOR{ worldVel->x, worldVel->y, worldVel->z } : FMOD_VECTOR{ 0.0f, 0.0f, 0.0f };
                ch->set3DAttributes(&pos, &vel);
            }

            for (const auto &dsp : dsps)
            {
                if (dsp && dsp->GetFmodDsp())
                {
                    ch->addDSP(FMOD_CHANNELCONTROL_DSP_TAIL, dsp->GetFmodDsp());
                }
            }

            ch->setPaused(false);
            m_ActiveChannels.push_back(ch);
            return ch;
        };

        m_LastPlayTime = currentTimeSeconds;

        if (playMode == SoundCuePlayMode::SimultaneousMix)
        {
            FMOD::Channel *firstChannel = nullptr;
            for (auto &entry : entries)
            {
                FMOD::Channel *ch = playEntry(entry);
                if (!firstChannel)
                    firstChannel = ch;
            }
            channel = firstChannel;
            return firstChannel;
        }

        const int32_t idx = SelectNextEntryIndex();
        if (idx < 0 || idx >= static_cast<int32_t>(entries.size()))
            return nullptr;

        channel = playEntry(entries[static_cast<size_t>(idx)]);
        return channel;
    }

    void SoundCue::StopAll()
    {
        for (FMOD::Channel *ch : m_ActiveChannels)
        {
            if (ch)
                ch->stop();
        }
        m_ActiveChannels.clear();
        channel = nullptr;
    }

    bool SoundCue::Serialize(const std::filesystem::path &filepath)
    {
        YAML::Emitter out;
        out << YAML::BeginMap;
        out << YAML::Key << "SoundCue" << YAML::Value << YAML::BeginMap;
        out << YAML::Key << "PlayMode" << YAML::Value << static_cast<int>(playMode);
        out << YAML::Key << "MixerBus" << YAML::Value << mixerBus;
        out << YAML::Key << "VolumeMin" << YAML::Value << volumeMin;
        out << YAML::Key << "VolumeMax" << YAML::Value << volumeMax;
        out << YAML::Key << "PitchMin" << YAML::Value << pitchMin;
        out << YAML::Key << "PitchMax" << YAML::Value << pitchMax;
        out << YAML::Key << "Cooldown" << YAML::Value << cooldownSeconds;
        out << YAML::Key << "MaxConcurrency" << YAML::Value << maxConcurrency;
        out << YAML::Key << "Spatial" << YAML::Value << spatial;
        out << YAML::Key << "MinDistance" << YAML::Value << minDistance;
        out << YAML::Key << "MaxDistance" << YAML::Value << maxDistance;

        out << YAML::Key << "Entries" << YAML::Value << YAML::BeginSeq;
        for (const auto &e : entries)
        {
            out << YAML::BeginMap;
            out << YAML::Key << "AudioHandle" << YAML::Value << static_cast<uint64_t>(e.audioHandle);
            out << YAML::Key << "Weight" << YAML::Value << e.weight;
            out << YAML::Key << "VolumeScale" << YAML::Value << e.volumeScale;
            out << YAML::Key << "PitchScale" << YAML::Value << e.pitchScale;
            out << YAML::EndMap;
        }
        out << YAML::EndSeq;
        out << YAML::EndMap;
        out << YAML::EndMap;

        std::ofstream fout(filepath);
        if (!fout.is_open())
            return false;
        fout << out.c_str();
        SetDirtyFlag(false);
        return true;
    }

    Ref<SoundCue> SoundCue::Deserialize(const std::filesystem::path &filepath)
    {
        std::error_code ec;
        if (!std::filesystem::exists(filepath, ec))
            return nullptr;

        YAML::Node root;
        try
        {
            root = YAML::LoadFile(filepath.string());
        }
        catch (...)
        {
            return nullptr;
        }

        const YAML::Node node = root["SoundCue"];
        if (!node)
            return nullptr;

        auto cue = Create();
        if (node["PlayMode"])       cue->playMode = static_cast<SoundCuePlayMode>(node["PlayMode"].as<int>());
        if (node["MixerBus"])       cue->mixerBus = node["MixerBus"].as<std::string>();
        if (node["VolumeMin"])      cue->volumeMin = node["VolumeMin"].as<float>();
        if (node["VolumeMax"])      cue->volumeMax = node["VolumeMax"].as<float>();
        if (node["PitchMin"])       cue->pitchMin = node["PitchMin"].as<float>();
        if (node["PitchMax"])       cue->pitchMax = node["PitchMax"].as<float>();
        if (node["Cooldown"])       cue->cooldownSeconds = node["Cooldown"].as<float>();
        if (node["MaxConcurrency"]) cue->maxConcurrency = node["MaxConcurrency"].as<uint32_t>();
        if (node["Spatial"])        cue->spatial = node["Spatial"].as<bool>();
        if (node["MinDistance"])    cue->minDistance = node["MinDistance"].as<float>();
        if (node["MaxDistance"])    cue->maxDistance = node["MaxDistance"].as<float>();

        if (const YAML::Node list = node["Entries"]; list && list.IsSequence())
        {
            for (const auto &item : list)
            {
                SoundCueEntry e;
                if (item["AudioHandle"]) e.audioHandle = AssetHandle(item["AudioHandle"].as<uint64_t>());
                if (item["Weight"])      e.weight = item["Weight"].as<float>();
                if (item["VolumeScale"]) e.volumeScale = item["VolumeScale"].as<float>();
                if (item["PitchScale"])  e.pitchScale = item["PitchScale"].as<float>();
                cue->entries.push_back(std::move(e));
            }
        }
        cue->SetReadyFlag(true);
        return cue;
    }

    Ref<SoundCue> SoundCue::Create()
    {
        return CreateRef<SoundCue>();
    }
}
