// Copyright (c) 2026 Evangelion Manuhutu

#include "ignite_pch.hpp"

#include "fmod_audio.hpp"
#include "fmod_sound.hpp"

namespace ignite {

    static FMOD_RESULT result;
    static FmodAudio *s_FmodAudio = nullptr;

    void FmodAudio::SetMasterVolume(const float volume)
    {
        if (!s_FmodAudio || !s_FmodAudio->m_MasterGroup)
            return;
        result = s_FmodAudio->m_MasterGroup->setVolume(volume); 
        FMOD_CHECK(result);
    }

    void FmodAudio::MuteMaster(const bool mute)
    {
        if (!s_FmodAudio || !s_FmodAudio->m_MasterGroup)
            return;
        result = s_FmodAudio->m_MasterGroup->setMute(mute);
        FMOD_CHECK(result);
    }

    void FmodAudio::SetListenerAttributes(const glm::vec3 &position, const glm::vec3 &velocity, const glm::vec3 &forward, const glm::vec3 &up)
    {
        if (!s_FmodAudio)
            return;

        glm::vec3 fwd = forward;
        const float fwdLen = glm::length(fwd);
        fwd = (fwdLen > 1e-5f) ? (fwd / fwdLen) : glm::vec3(0.0f, 0.0f, -1.0f);

        glm::vec3 right = glm::cross(fwd, up);
        const float rightLen = glm::length(right);
        if (rightLen <= 1e-5f)
        {
            const glm::vec3 fallbackUp = (std::abs(fwd.y) < 0.99f) ? glm::vec3(0.0f, 1.0f, 0.0f) : glm::vec3(0.0f, 0.0f, 1.0f);
            right = glm::normalize(glm::cross(fwd, fallbackUp));
        }
        else
        {
            right /= rightLen;
        }
        const glm::vec3 orthoUp = glm::normalize(glm::cross(right, fwd));

        s_FmodAudio->listenerPos = { position.x, position.y, position.z };
        s_FmodAudio->listenerVel = { velocity.x, velocity.y, velocity.z };
        s_FmodAudio->listenerForward = { fwd.x, fwd.y, fwd.z };
        s_FmodAudio->listenerUp = { orthoUp.x, orthoUp.y, orthoUp.z };

        if (s_FmodAudio->m_System)
        {
            s_FmodAudio->m_System->set3DListenerAttributes(
                0,
                &s_FmodAudio->listenerPos,
                &s_FmodAudio->listenerVel,
                &s_FmodAudio->listenerForward,
                &s_FmodAudio->listenerUp);
        }
    }

    void FmodAudio::Set3DSettings(float dopplerScale, float distanceFactor, float rolloffScale)
    {
        if (!s_FmodAudio || !s_FmodAudio->m_System)
            return;

        const float clampedDoppler = std::max(0.0f, dopplerScale);
        const float clampedDistFactor = std::max(0.001f, distanceFactor);
        const float clampedRolloff = std::max(0.0f, rolloffScale);
        s_FmodAudio->m_System->set3DSettings(clampedDoppler, clampedDistFactor, clampedRolloff);
    }

    glm::vec3 FmodAudio::GetListenerPosition()
    {
        if (!s_FmodAudio) return glm::vec3(0.0f);
        return { s_FmodAudio->listenerPos.x, s_FmodAudio->listenerPos.y, s_FmodAudio->listenerPos.z };
    }

    glm::vec3 FmodAudio::GetListenerVelocity()
    {
        if (!s_FmodAudio) return glm::vec3(0.0f);
        return { s_FmodAudio->listenerVel.x, s_FmodAudio->listenerVel.y, s_FmodAudio->listenerVel.z };
    }

    glm::vec3 FmodAudio::GetListenerForward()
    {
        if (!s_FmodAudio) return glm::vec3(0.0f, 0.0f, -1.0f);
        return { s_FmodAudio->listenerForward.x, s_FmodAudio->listenerForward.y, s_FmodAudio->listenerForward.z };
    }

    glm::vec3 FmodAudio::GetListenerUp()
    {
        if (!s_FmodAudio) return glm::vec3(0.0f, 1.0f, 0.0f);
        return { s_FmodAudio->listenerUp.x, s_FmodAudio->listenerUp.y, s_FmodAudio->listenerUp.z };
    }

    void FmodAudio::Update()
    {
        if (!s_FmodAudio || !s_FmodAudio->m_System)
            return;
        s_FmodAudio->m_System->update();
    }

    void FmodAudio::Init()
    {
        s_FmodAudio = new FmodAudio();

        result = FMOD::System_Create(&s_FmodAudio->m_System);
        FMOD_CHECK(result);

        result = s_FmodAudio->m_System->init(64, FMOD_INIT_NORMAL | FMOD_INIT_3D_RIGHTHANDED, nullptr);
        FMOD_CHECK(result);

        s_FmodAudio->m_MasterGroup = FmodAudio::CreateChannelGroup("Master");

        // Initialize listener position
        s_FmodAudio->listenerPos = { 0.0f, 0.0f, 0.0f };
        s_FmodAudio->listenerVel = { 0.0f, 0.0f, 0.0f };
        s_FmodAudio->listenerForward = { 0.0f, 0.0f, -1.0f };
        s_FmodAudio->listenerUp = { 0.0f, 1.0f, 0.0f };
        s_FmodAudio->m_System->set3DListenerAttributes(
            0,
            &s_FmodAudio->listenerPos,
            &s_FmodAudio->listenerVel,
            &s_FmodAudio->listenerForward,
            &s_FmodAudio->listenerUp);
    }

    void FmodAudio::Shutdown()
    {
        if (!s_FmodAudio)
        {
            return;
        }

        if (s_FmodAudio->m_System)
        {
            s_FmodAudio->m_System->mixerSuspend();

            if (s_FmodAudio->m_MasterGroup)
            {
                s_FmodAudio->m_MasterGroup->stop();
                s_FmodAudio->m_MasterGroup->release();
                s_FmodAudio->m_MasterGroup = nullptr;
            }

            for (auto &[name, group] : s_FmodAudio->m_ChannelGroups)
            {
                if (group)
                {
                    group->stop();
                    group->release();
                }
            }

            s_FmodAudio->m_ChannelGroups.clear();

            s_FmodAudio->m_System->mixerResume();
            s_FmodAudio->m_System->update();

            result = s_FmodAudio->m_System->close();
            FMOD_CHECK(result);
            result = s_FmodAudio->m_System->release();
            FMOD_CHECK(result);
            s_FmodAudio->m_System = nullptr;
        }

        delete s_FmodAudio;
        s_FmodAudio = nullptr;
    }

    FMOD::ChannelGroup* FmodAudio::CreateChannelGroup(const std::string &name)
    {
        if (!s_FmodAudio || !s_FmodAudio->m_System)
            return nullptr;
        FMOD::ChannelGroup* group = nullptr;
        s_FmodAudio->m_System->createChannelGroup(name.c_str(), &group);
        s_FmodAudio->m_ChannelGroups[name] = group;
        return group;
    }
    
    std::unordered_map<std::string, FMOD::ChannelGroup*> FmodAudio::GetChannelGroupMap()
    {
        return s_FmodAudio ? s_FmodAudio->m_ChannelGroups : std::unordered_map<std::string, FMOD::ChannelGroup*>{};    
    }

    FMOD::ChannelGroup* FmodAudio::GetChannelGroup(const std::string& name)
    {
        if (s_FmodAudio && s_FmodAudio->m_ChannelGroups.contains(name))
            return s_FmodAudio->m_ChannelGroups[name];
        return nullptr;
    }

    FmodAudio &FmodAudio::GetInstance()
    {
        return *s_FmodAudio;
    }

    FMOD::System* FmodAudio::GetFmodSystem()
    {
        return s_FmodAudio ? s_FmodAudio->m_System : nullptr;
    }

    FMOD::ChannelGroup* FmodAudio::GetMasterChannel()
    {
        return s_FmodAudio ? s_FmodAudio->m_MasterGroup : nullptr;
    }

    float FmodAudio::GetMasterVolume()
    {
        if (!s_FmodAudio || !s_FmodAudio->m_MasterGroup)
            return 0.0f;
        float volume = 0.0f;
        s_FmodAudio->m_MasterGroup->getVolume(&volume);
        return volume;
    }
}
