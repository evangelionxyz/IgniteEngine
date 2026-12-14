// Copyright (c) 2026 Evangelion Manuhutu | IGNITE STUDIO

#include "pch.hpp"
#include "panels/inspector/inspector_component_registry.hpp"
#include "panels/scene_panel.hpp"
#include "panels/content_browser_panel.hpp"
#include "editor_layer.hpp"
#include "ignite/asset/asset_manager.hpp"
#include "ignite/asset/asset_importer.hpp"
#include "ignite/audio/fmod_sound.hpp"
#include "ignite/audio/fmod_dsp.hpp"
#include "ignite/core/application.hpp"
#include "ignite/core/signal_bus.hpp"
#include "ignite/core/signals/asset_signal.hpp"
#include "ignite/core/platform_utils.hpp"
#include "ignite/graphics/texture.hpp"
#include "ignite/graphics/font.hpp"
#include "ignite/graphics/objects/mesh.hpp"
#include "ignite/graphics/objects/material_2d.hpp"
#include "ignite/graphics/gi/gi_baker.hpp"
#include "ignite/animation/animator/animator_controller.hpp"
#include "ignite/scene/scene_manager.hpp"
#include "ignite/scene/prefab.hpp"
#include "ignite/scene/sprite_sheet.hpp"
#include "ignite/scene/component_property_command.hpp"
#include "ignite/scripting/script_engine.hpp"
#include "ignite/scripting/script_field.hpp"
#include "ignite/scripting/script_instance.hpp"
#include "ignite/scripting/lua/lua_script.hpp"
#include "ignite/scripting/lua/lua_script_runtime.hpp"
#include "ignite/terrain/terrain_builder.hpp"
#include "ignite/globals/globals.hpp"
#include "ext/editor_ui.hpp"
#include "ext/imgui_knobs.hpp"
#include "ext/imgui_orientation.hpp"
#include "states.hpp"

#include <glm/gtc/type_ptr.hpp>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <format>

namespace ignite
{
    void RegisterAudioComponentDrawers(InspectorComponentRegistry &registry)
    {
        registry.Register(CompType_AudioSource, "AudioSource", 320, [](InspectorContext &ctx)
        {
            Scene *m_Scene = ctx.scene;
            EditorLayer *m_EditorLayer = ctx.editorLayer;
            Entity selectedEntity = ctx.entity;
            AssetManager *assetManager = ctx.assetManager;
            Project *project = m_EditorLayer ? m_EditorLayer->GetActiveProject().get() : nullptr;
            (void)m_Scene; (void)m_EditorLayer; (void)selectedEntity; (void)assetManager; (void)project;

            ctx.RenderComponent<AudioSourceComponent>("Audio Source", [ & ]()
            {
                auto &c = selectedEntity.GetComponent<AudioSourceComponent>();

                const bool isLoaded = c.handle != AssetHandle(0);
                std::string label = isLoaded ? assetManager->GetAssetDisplayName(c.handle) : "Drag Here";

                UI::DrawButtonWithColumn("Audio", label.c_str(), nullptr, [ & ]()
                {
                    if (ImGui::BeginDragDropTarget())
                    {
                        if (const ImGuiPayload *payload = ImGui::AcceptDragDropPayload(DND_PAYLOAD_CONTENT_BROWSER_ITEM))
                        {
                            if (payload->DataSize == sizeof(AssetHandle))
                            {
                                AssetHandle handle = *static_cast<AssetHandle *>(payload->Data);
                                if (handle != AssetHandle(0))
                                {
                                    AssetMetaData metadata = assetManager->GetMetaData(handle);
                                    if (metadata.type == AssetType::Audio)
                                    {
                                        c.handle = handle;
                                        Ref<FmodSound> sound = assetManager->GetAsset<FmodSound>(handle);
                                    }
                                }
                            }
                        }
                        ImGui::EndDragDropTarget();
                    }

                    if (isLoaded)
                    {
                        ctx.DrawRevealAssetButton(c.handle, "##RevealAudio");
                        ImGui::SameLine(0.0f, 4.0f);
                        if (UI::IconButton("##ClearAudio", ICON_LC_X, UI::ButtonVariant::Outline, UI::ButtonSize::IconSm, "Clear Audio"))
                        {
                            c.handle = AssetHandle(0);
                        }
                    }
                });

                if (isLoaded)
                {
                    if (Ref<FmodSound> sound = assetManager->GetAsset<FmodSound>(c.handle))
                    {
                        std::string soundId = std::format("##{}", (uint64_t)c.handle);

                        ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x);
                        ImGui::BeginGroup();
                        if (UI::Button("Play", UI::ButtonVariant::Primary, UI::ButtonSize::Small, ImVec2(0.0f, 22.0f), ICON_LC_PLAY))
                        {
                            sound->Stop();
                            sound->Play();
                            sound->SetVolume(c.volume);
                            sound->SetPitch(c.pitch);
                            sound->SetPan(c.pan);
                            sound->SetMode(c.loop ? FMOD_LOOP_NORMAL : FMOD_LOOP_OFF);
                        }

                        ImGui::SameLine(0.0f, 4.0f);
                        if (UI::Button("Stop", UI::ButtonVariant::Outline, UI::ButtonSize::Small, ImVec2(0.0f, 22.0f), ICON_LC_SQUARE))
                        {
                            sound->Stop();
                        }

                        const bool isPlaying = sound->IsPlaying();
                        const bool isPaused = sound->IsPaused();

                        ImGui::SameLine(0.0f, 4.0f);
                        const char *pauseLabel = !isPaused ? "Pause" : "Resume";
                        const char *pauseIcon = !isPaused ? ICON_LC_PAUSE : ICON_LC_PLAY;
                        if (UI::Button(pauseLabel, UI::ButtonVariant::Secondary, UI::ButtonSize::Small, ImVec2(0.0f, 22.0f), pauseIcon, false, !isPlaying && !isPaused))
                        {
                            if (sound->IsPaused())
                                sound->Resume();
                            else if (isPlaying)
                                sound->Pause();
                        }

                        ImGui::EndGroup();

                        if (UI::DrawFloatControl("Volume", &c.volume, 0.001f, 0.0f, 1.0f, 1.0f))
                        {
                            sound->SetVolume(c.volume);
                        }

                        if (UI::DrawFloatControl("Pitch", &c.pitch, 0.001f, 0.0f, 5.0f, 1.0f))
                        {
                            sound->SetPitch(c.pitch);
                        }
                        if (UI::DrawFloatControl("Pan", &c.pan, 0.001f, -1.0f, 1.0f, 0.0f))
                        {
                            sound->SetPan(c.pan);
                        }

                        if (UI::DrawSwitch("Play On Start", &c.playOnStart))
                        {
                        }

                        static const char *rolloffLabels[] = { "Inverse", "Linear", "Linear Square", "Inverse Tapered" };
                        int rolloffIdx = static_cast<int>(c.rolloffMode);
                        if (UI::DrawComboBox("3D Rolloff", rolloffLabels, IM_ARRAYSIZE(rolloffLabels), &rolloffIdx))
                        {
                            c.rolloffMode = static_cast<AudioSourceComponent::AudioRolloffMode>(rolloffIdx);
                        }

                        static const char *busLabels[] = { "Master", "SFX", "Music", "Voice", "Ambient", "UI" };
                        int busIdx = 1;
                        for (int bi = 0; bi < static_cast<int>(IM_ARRAYSIZE(busLabels)); ++bi)
                        {
                            if (c.mixerBus == busLabels[bi]) { busIdx = bi; break; }
                        }
                        if (UI::DrawComboBox("Mixer Bus", busLabels, IM_ARRAYSIZE(busLabels), &busIdx))
                        {
                            c.mixerBus = busLabels[busIdx];
                        }

                        UI::DrawSwitch("Jolt Occlusion Raycast", &c.enableOcclusion);
                        if (c.enableOcclusion)
                        {
                            UI::DrawFloatControl("Occlusion Strength", &c.occlusionStrength, 0.02f, 0.0f, 1.0f);
                            UI::DrawFloatControl("Occlusion Smoothing", &c.occlusionSmoothSpeed, 0.25f, 0.5f, 30.0f);
                            ImGui::TextDisabled("Live Occlusion: %.2f", c.runtimeOcclusion);
                        }

                        if (UI::DrawSwitch("Loop", &c.loop))
                        {
                            if (c.loop)
                                sound->SetMode(FMOD_LOOP_NORMAL);
                            else
                                sound->SetMode(FMOD_LOOP_OFF);
                        }

                        if (UI::DrawSwitch("Spatial (3D)", &c.spatial))
                        {
                            sound->SetSpatial(c.spatial);
                            if (c.spatial)
                            {
                                sound->Set3DMinMaxDistance(c.minDistance, c.maxDistance);
                                sound->Set3DAttributes(selectedEntity.GetTransform().world.translation, glm::vec3(0.0f));
                            }
                        }

                        if (c.spatial)
                        {
                            if (UI::DrawFloatControl("Min Distance", &c.minDistance, 0.1f, 0.01f, 1000.0f, 1.0f))
                            {
                                c.minDistance = std::max(0.01f, c.minDistance);
                                if (c.maxDistance < c.minDistance)
                                    c.maxDistance = c.minDistance;
                                sound->Set3DMinMaxDistance(c.minDistance, c.maxDistance);
                            }
                            if (UI::DrawFloatControl("Max Distance", &c.maxDistance, 0.5f, c.minDistance, 10000.0f, 50.0f))
                            {
                                c.maxDistance = std::max(c.minDistance, c.maxDistance);
                                sound->Set3DMinMaxDistance(c.minDistance, c.maxDistance);
                            }
                        }

                        bool dspChainChanged = false;

                        if (UI::Button("Add DSP", UI::ButtonVariant::Outline, UI::ButtonSize::Small, ImVec2(0.0f, 22.0f), ICON_LC_PLUS))
                        {
                            UI::OpenPopupMenu("##add_audio_dsp_popup");
                        }

                        if (UI::BeginPopupMenu("##add_audio_dsp_popup"))
                        {
                            UI::ContextMenuLabel("Audio DSP Effects");
                            UI::ContextMenuSeparator();
                            if (UI::ContextMenuItem("Reverb", nullptr, ICON_LC_AUDIO_LINES, false, true, UI::Accent::Audio))
                            {
                                AudioSourceComponent::DspSettings dsp;
                                dsp.type = AudioSourceComponent::DspType::Reverb;
                                c.dsps.push_back(dsp);
                                dspChainChanged = true;
                            }
                            if (UI::ContextMenuItem("Distortion", nullptr, ICON_LC_ZAP, false, true, UI::Accent::Audio))
                            {
                                AudioSourceComponent::DspSettings dsp;
                                dsp.type = AudioSourceComponent::DspType::Distortion;
                                c.dsps.push_back(dsp);
                                dspChainChanged = true;
                            }
                            if (UI::ContextMenuItem("Chorus", nullptr, ICON_LC_AUDIO_WAVEFORM, false, true, UI::Accent::Audio))
                            {
                                AudioSourceComponent::DspSettings dsp;
                                dsp.type = AudioSourceComponent::DspType::Chorus;
                                c.dsps.push_back(dsp);
                                dspChainChanged = true;
                            }
                            if (UI::ContextMenuItem("Compressor", nullptr, ICON_LC_SLIDERS_HORIZONTAL, false, true, UI::Accent::Audio))
                            {
                                AudioSourceComponent::DspSettings dsp;
                                dsp.type = AudioSourceComponent::DspType::Compressor;
                                c.dsps.push_back(dsp);
                                dspChainChanged = true;
                            }
                            if (UI::ContextMenuItem("Delay", nullptr, ICON_LC_TIMER, false, true, UI::Accent::Audio))
                            {
                                AudioSourceComponent::DspSettings dsp;
                                dsp.type = AudioSourceComponent::DspType::Delay;
                                c.dsps.push_back(dsp);
                                dspChainChanged = true;
                            }

                            UI::EndContextMenu();
                        }

                        if (!c.dsps.empty())
                        {
                            ImGui::SeparatorText("DSP Chain");

                            int removeIndex = -1;
                            ImGuiListClipper clipper;
                            clipper.Begin(static_cast<int>(c.dsps.size()));
                            while (clipper.Step())
                            {
                                for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; ++i)
                                {
                                    auto &dsp = c.dsps[static_cast<size_t>(i)];
                                    ImGui::PushID(i);

                                    const char *dspTypeName = "DSP";
                                    switch (dsp.type)
                                    {
                                    case AudioSourceComponent::DspType::Reverb: dspTypeName = "Reverb"; break;
                                    case AudioSourceComponent::DspType::Distortion: dspTypeName = "Distortion"; break;
                                    case AudioSourceComponent::DspType::Chorus: dspTypeName = "Chorus"; break;
                                    case AudioSourceComponent::DspType::Compressor: dspTypeName = "Compressor"; break;
                                    case AudioSourceComponent::DspType::Delay: dspTypeName = "Delay"; break;
                                    }

                                    const std::string header = std::format("{} ##{}", dspTypeName, i);
                                    if (ImGui::CollapsingHeader(header.c_str(), ImGuiTreeNodeFlags_DefaultOpen))
                                    {
                                        dspChainChanged |= UI::DrawSwitch("Enabled", &dsp.enabled);
                                        if (UI::Button("Remove DSP", UI::ButtonVariant::Destructive, UI::ButtonSize::Small, ImVec2(0.0f, 22.0f), ICON_LC_TRASH_2))
                                        {
                                            removeIndex = i;
                                        }

                                        switch (dsp.type)
                                        {
                                        case AudioSourceComponent::DspType::Reverb:
                                            dspChainChanged |= UI::DrawFloatControl("Decay Time", &dsp.reverbDecayTime, 1.0f, 100.0f, 2000.0f);
                                            dspChainChanged |= UI::DrawFloatControl("Early Delay", &dsp.reverbEarlyDelay, 0.1f, 0.0f, 300.0f);
                                            dspChainChanged |= UI::DrawFloatControl("Late Delay", &dsp.reverbLateDelay, 0.1f, 0.0f, 300.0f);
                                            dspChainChanged |= UI::DrawFloatControl("HF Reference", &dsp.reverbHighFrequencyReference, 1.0f, 20.0f, 20000.0f);
                                            dspChainChanged |= UI::DrawFloatControl("Diffusion", &dsp.reverbDiffusion, 0.1f, 10.0f, 100.0f);
                                            dspChainChanged |= UI::DrawFloatControl("Density", &dsp.reverbDensity, 0.1f, 10.0f, 100.0f);
                                            dspChainChanged |= UI::DrawFloatControl("Low Shelf Gain", &dsp.reverbLowShelfGain, 1.0f, 20.0f, 1000.0f);
                                            dspChainChanged |= UI::DrawFloatControl("High Cut", &dsp.reverbHighCut, 1.0f, 20.0f, 20000.0f);
                                            dspChainChanged |= UI::DrawFloatControl("Dry Level", &dsp.reverbDryLevel, 0.1f, -80.0f, 20.0f);
                                            dspChainChanged |= UI::DrawFloatControl("Wet Level", &dsp.reverbWetLevel, 0.1f, -80.0f, 20.0f);
                                            break;
                                        case AudioSourceComponent::DspType::Distortion:
                                            dspChainChanged |= UI::DrawFloatControl("Distortion", &dsp.distortionLevel, 0.01f, 0.0f, 1.0f);
                                            break;
                                        case AudioSourceComponent::DspType::Chorus:
                                            dspChainChanged |= UI::DrawFloatControl("Mix", &dsp.chorusMix, 0.1f, 0.0f, 100.0f);
                                            dspChainChanged |= UI::DrawFloatControl("Rate", &dsp.chorusRate, 0.01f, 0.0f, 20.0f);
                                            dspChainChanged |= UI::DrawFloatControl("Depth", &dsp.chorusDepth, 0.1f, 0.0f, 100.0f);
                                            break;
                                        case AudioSourceComponent::DspType::Compressor:
                                            dspChainChanged |= UI::DrawFloatControl("Threshold", &dsp.compressorThreshold, 0.1f, -60.0f, 0.0f);
                                            dspChainChanged |= UI::DrawFloatControl("Ratio", &dsp.compressorRatio, 0.01f, 0.0f, 5.0f);
                                            dspChainChanged |= UI::DrawFloatControl("Release", &dsp.compressorRelease, 1.0f, 10.0f, 5000.0f);
                                            dspChainChanged |= UI::DrawFloatControl("Gain Makeup", &dsp.compressorGainMakeup, 0.1f, -30.0f, 30.0f);
                                            dspChainChanged |= UI::DrawSwitch("Use Sidechain", &dsp.compressorUseSidechain);
                                            break;
                                        case AudioSourceComponent::DspType::Delay:
                                            dspChainChanged |= UI::DrawFloatControl("Delay (ms)", &dsp.delayMs, 1.0f, 0.0f, 10000.0f);
                                            dspChainChanged |= UI::DrawFloatControl("Feedback", &dsp.delayFeedback, 0.1f, 0.0f, 100.0f);
                                            break;
                                        }
                                    }

                                    ImGui::PopID();
                                }
                            }

                            if (removeIndex >= 0 && removeIndex < static_cast<int>(c.dsps.size()))
                            {
                                c.dsps.erase(c.dsps.begin() + removeIndex);
                                dspChainChanged = true;
                            }
                        }

                        if (dspChainChanged)
                        {
                            sound->ClearDsps(true);

                            for (const auto &dspSettings : c.dsps)
                            {
                                FMOD::DSP *dsp = nullptr;
                                FMOD_DSP_TYPE dspType = FMOD_DSP_TYPE_UNKNOWN;

                                switch (dspSettings.type)
                                {
                                case AudioSourceComponent::DspType::Reverb: dspType = FMOD_DSP_TYPE_SFXREVERB; break;
                                case AudioSourceComponent::DspType::Distortion: dspType = FMOD_DSP_TYPE_DISTORTION; break;
                                case AudioSourceComponent::DspType::Chorus: dspType = FMOD_DSP_TYPE_CHORUS; break;
                                case AudioSourceComponent::DspType::Compressor: dspType = FMOD_DSP_TYPE_COMPRESSOR; break;
                                case AudioSourceComponent::DspType::Delay: dspType = FMOD_DSP_TYPE_ECHO; break;
                                }

                                if (dspType == FMOD_DSP_TYPE_UNKNOWN)
                                {
                                    continue;
                                }

                                if (FmodAudio::GetFmodSystem()->createDSPByType(dspType, &dsp) != FMOD_OK || !dsp)
                                {
                                    continue;
                                }

                                switch (dspSettings.type)
                                {
                                case AudioSourceComponent::DspType::Reverb:
                                    dsp->setParameterFloat(FMOD_DSP_SFXREVERB_DECAYTIME, dspSettings.reverbDecayTime);
                                    dsp->setParameterFloat(FMOD_DSP_SFXREVERB_EARLYDELAY, dspSettings.reverbEarlyDelay);
                                    dsp->setParameterFloat(FMOD_DSP_SFXREVERB_LATEDELAY, dspSettings.reverbLateDelay);
                                    dsp->setParameterFloat(FMOD_DSP_SFXREVERB_HFREFERENCE, dspSettings.reverbHighFrequencyReference);
                                    dsp->setParameterFloat(FMOD_DSP_SFXREVERB_DIFFUSION, dspSettings.reverbDiffusion);
                                    dsp->setParameterFloat(FMOD_DSP_SFXREVERB_DENSITY, dspSettings.reverbDensity);
                                    dsp->setParameterFloat(FMOD_DSP_SFXREVERB_LOWSHELFFREQUENCY, dspSettings.reverbLowShelfGain);
                                    dsp->setParameterFloat(FMOD_DSP_SFXREVERB_HIGHCUT, dspSettings.reverbHighCut);
                                    dsp->setParameterFloat(FMOD_DSP_SFXREVERB_DRYLEVEL, dspSettings.reverbDryLevel);
                                    dsp->setParameterFloat(FMOD_DSP_SFXREVERB_WETLEVEL, dspSettings.reverbWetLevel);
                                    break;
                                case AudioSourceComponent::DspType::Distortion:
                                    dsp->setParameterFloat(FMOD_DSP_DISTORTION_LEVEL, dspSettings.distortionLevel);
                                    break;
                                case AudioSourceComponent::DspType::Chorus:
                                    dsp->setParameterFloat(FMOD_DSP_CHORUS_MIX, dspSettings.chorusMix);
                                    dsp->setParameterFloat(FMOD_DSP_CHORUS_RATE, dspSettings.chorusRate);
                                    dsp->setParameterFloat(FMOD_DSP_CHORUS_DEPTH, dspSettings.chorusDepth);
                                    break;
                                case AudioSourceComponent::DspType::Compressor:
                                    dsp->setParameterFloat(FMOD_DSP_COMPRESSOR_THRESHOLD, dspSettings.compressorThreshold);
                                    dsp->setParameterFloat(FMOD_DSP_COMPRESSOR_RATIO, dspSettings.compressorRatio);
                                    dsp->setParameterFloat(FMOD_DSP_COMPRESSOR_RELEASE, dspSettings.compressorRelease);
                                    dsp->setParameterFloat(FMOD_DSP_COMPRESSOR_GAINMAKEUP, dspSettings.compressorGainMakeup);
                                    dsp->setParameterBool(FMOD_DSP_COMPRESSOR_USESIDECHAIN, dspSettings.compressorUseSidechain);
                                    break;
                                case AudioSourceComponent::DspType::Delay:
                                    dsp->setParameterFloat(FMOD_DSP_ECHO_DELAY, dspSettings.delayMs);
                                    dsp->setParameterFloat(FMOD_DSP_ECHO_FEEDBACK, dspSettings.delayFeedback);
                                    break;
                                }

                                dsp->setActive(dspSettings.enabled);
                                sound->AddDsp(dsp);
                            }

                        }
                    }
                }
            });
        });

        registry.Register(CompType_AudioListener, "AudioListener", 330, [](InspectorContext &ctx)
        {
            Scene *m_Scene = ctx.scene;
            EditorLayer *m_EditorLayer = ctx.editorLayer;
            Entity selectedEntity = ctx.entity;
            AssetManager *assetManager = ctx.assetManager;
            Project *project = m_EditorLayer ? m_EditorLayer->GetActiveProject().get() : nullptr;
            (void)m_Scene; (void)m_EditorLayer; (void)selectedEntity; (void)assetManager; (void)project;

            ctx.RenderComponent<AudioListenerComponent>("Audio Listener", [ & ]()
            {
                auto &c = selectedEntity.GetComponent<AudioListenerComponent>();

                UI::DrawSwitch("Enabled", &c.enabled);

                if (UI::DrawSwitch("Primary", &c.primary))
                {
                    if (c.primary && m_Scene && m_Scene->registry)
                    {
                        for (entt::entity e : m_Scene->registry->view<AudioListenerComponent>())
                        {
                            if (e != static_cast<entt::entity>(selectedEntity))
                            {
                                m_Scene->registry->get<AudioListenerComponent>(e).primary = false;
                            }
                        }
                    }
                }

                if (UI::DrawFloatControl("Doppler Scale", &c.dopplerScale, 0.05f, 0.0f, 10.0f, 1.0f))
                {
                    c.dopplerScale = std::clamp(c.dopplerScale, 0.0f, 10.0f);
                }
                if (UI::DrawFloatControl("Distance Factor", &c.distanceFactor, 0.05f, 0.001f, 1000.0f, 1.0f))
                {
                    c.distanceFactor = std::clamp(c.distanceFactor, 0.001f, 1000.0f);
                }
                if (UI::DrawFloatControl("Rolloff Scale", &c.rolloffScale, 0.05f, 0.0f, 10.0f, 1.0f))
                {
                    c.rolloffScale = std::clamp(c.rolloffScale, 0.0f, 10.0f);
                }
            });
        });

    }
}
