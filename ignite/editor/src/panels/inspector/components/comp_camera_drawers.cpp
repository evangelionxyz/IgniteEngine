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
    void RegisterCameraComponentDrawers(InspectorComponentRegistry &registry)
    {
        registry.Register(CompType_Camera, "Camera", 180, [](InspectorContext &ctx)
        {
            Scene *m_Scene = ctx.scene;
            EditorLayer *m_EditorLayer = ctx.editorLayer;
            Entity selectedEntity = ctx.entity;
            AssetManager *assetManager = ctx.assetManager;
            Project *project = m_EditorLayer ? m_EditorLayer->GetActiveProject().get() : nullptr;
            (void)m_Scene; (void)m_EditorLayer; (void)selectedEntity; (void)assetManager; (void)project;

            ctx.RenderComponent<CameraComponent>("Camera", [ & ]()
            {
                auto &c = selectedEntity.GetComponent<CameraComponent>();
                auto &s_CameraBefore = ctx.scratch->cameraBefore;

                // Projection
                {
                    static const char *projectionTypeStr[] = { "Orthographic", "Perspective" };
                    auto projectionIdx = static_cast<int>(c.camera.projectionType);
                    if (UI::DrawComboBox("Projection", projectionTypeStr, IM_ARRAYSIZE(projectionTypeStr), &projectionIdx))
                    {
                        c.camera.projectionType = static_cast<ProjectionType>(projectionIdx);
                        c.dirty = true;
                    }
                }

                // Aspect Ratio
                {
                    static const char *aspectRatioLabels[] = { "Free", "16:9", "16:10", "4:3", "21:9", "1:1" };
                    auto aspectRatioIndex = static_cast<int>(c.camera.GetAspectRatioPreset());
                    if (UI::DrawComboBox("Aspect Ratio", aspectRatioLabels, IM_ARRAYSIZE(aspectRatioLabels), &aspectRatioIndex))
                    {
                        c.camera.SetAspectRatioPreset(static_cast<SceneCamera::AspectRatioPreset>(aspectRatioIndex));
                        c.dirty = true;
                    }
                }

                if (c.camera.projectionType == ProjectionType::Perspective)
                {
                    UI::State fovState = UI::DrawFloatControl("Fov", &c.camera.fov, 0.025f, 0.0f, FLT_MAX);
                    if (fovState.isItemActivated)
                        s_CameraBefore = c;
                    if (fovState.isItemEdited)
                        c.dirty = true;
                    if (fovState.isItemDeactivatedAfterEdit)
                        CommandManager::AddCommand(CreateScope<ComponentPropertyCommand<CameraComponent>>(m_Scene, selectedEntity.GetUUID(), s_CameraBefore, c));
                }
                else
                {
                    UI::State orthoState = UI::DrawFloatControl("Ortho Size", &c.camera.orthoSize, 0.025f, 0.0f, FLT_MAX);
                    if (orthoState.isItemActivated)
                        s_CameraBefore = c;
                    if (orthoState.isItemEdited)
                        c.dirty = true;
                    if (orthoState.isItemDeactivatedAfterEdit)
                        CommandManager::AddCommand(CreateScope<ComponentPropertyCommand<CameraComponent>>(m_Scene, selectedEntity.GetUUID(), s_CameraBefore, c));
                }

                UI::State nearState = UI::DrawFloatControl("Near", &c.camera.nearPlane, 0.025f, 0.0f, FLT_MAX);
                if (nearState.isItemActivated)
                    s_CameraBefore = c;
                if (nearState.isItemEdited)
                    c.dirty = true;
                if (nearState.isItemDeactivatedAfterEdit)
                    CommandManager::AddCommand(CreateScope<ComponentPropertyCommand<CameraComponent>>(m_Scene, selectedEntity.GetUUID(), s_CameraBefore, c));

                UI::State farState = UI::DrawFloatControl("Far", &c.camera.farPlane, 0.025f, 0.0f, FLT_MAX);
                if (farState.isItemActivated)
                    s_CameraBefore = c;
                if (farState.isItemEdited)
                    c.dirty = true;
                if (farState.isItemDeactivatedAfterEdit)
                    CommandManager::AddCommand(CreateScope<ComponentPropertyCommand<CameraComponent>>(m_Scene, selectedEntity.GetUUID(), s_CameraBefore, c));

                {
                    CameraComponent before = c;
                    if (UI::DrawSwitch("Primary", &c.primary).isItemEdited)
                    {
                        c.dirty = true;
                        CommandManager::AddCommand(CreateScope<ComponentPropertyCommand<CameraComponent>>(m_Scene, selectedEntity.GetUUID(), before, c));
                    }
                }

                if (ImGui::TreeNodeEx("Render Properties", ImGuiTreeNodeFlags_Framed | ImGuiTreeNodeFlags_DefaultOpen))
                {
                    auto &pp = c.camera.postProcessing;

                    bool camGraphicsSynced = false;
                    if (ImGui::TreeNodeEx("Anti aliasing"))
                    {
                        if (ImGui::TreeNodeEx("TAA", ImGuiTreeNodeFlags_DefaultOpen))
                        {
                            if (UI::DrawSwitch("Enable", &pp.taaProperties.enable))
                            {
                                if (pp.taaProperties.enable)
                                {
                                    pp.msaaProperties.enable = false;
                                    pp.enableFXAA = false;
                                }
                                c.dirty = true;
                                camGraphicsSynced = true;
                            }
                            if (UI::DrawFloatControl("Blend Factor", &pp.taaProperties.blendFactor, 0.025f, 0.01f, 1.0f, 1.0f))
                            {
                                c.dirty = true;
                                camGraphicsSynced = true;
                            }
                            ImGui::TreePop();
                        }

                        if (ImGui::TreeNodeEx("MSAA", ImGuiTreeNodeFlags_DefaultOpen))
                        {
                            if (UI::DrawSwitch("Enable", &pp.msaaProperties.enable))
                            {
                                if (pp.msaaProperties.enable)
                                {
                                    pp.taaProperties.enable = false;
                                    pp.enableFXAA = false;
                                }
                                c.dirty = true;
                                camGraphicsSynced = true;
                            }
                            if (UI::DrawIntControl("Samples", &pp.msaaProperties.sampleCount, 1, 1, 16))
                            {
                                c.dirty = true;
                                camGraphicsSynced = true;
                            }
                            ImGui::TreePop();
                        }

                        if (ImGui::TreeNodeEx("FXAA", ImGuiTreeNodeFlags_DefaultOpen))
                        {
                            if (UI::DrawSwitch("Enable", &pp.enableFXAA))
                            {
                                if (pp.enableFXAA)
                                {
                                    pp.taaProperties.enable = false;
                                    pp.msaaProperties.enable = false;
                                }
                                c.dirty = true;
                                camGraphicsSynced = true;
                            }
                            ImGui::TreePop();
                        }

                        ImGui::TreePop();
                    }

                    if (ImGui::TreeNodeEx("Render scale & Upscaling"))
                    {
                        static const char *upscaleModes[] = { "Off", "TAAU", "FSR 1.0 (EASU + RCAS)", "FSR 3 (FidelityFX SDK)" };
                        int upIdx = static_cast<int>(pp.upscalingMode);
                        if (UI::DrawComboBox("Upscaling Mode", upscaleModes, IM_ARRAYSIZE(upscaleModes), &upIdx))
                        {
                            pp.upscalingMode = static_cast<UpscalingMode>(upIdx);
                            c.dirty = true;
                            camGraphicsSynced = true;
                        }
                        if (pp.upscalingMode != UpscalingMode::Off)
                        {
                            c.dirty |= UI::DrawFloatControl("Sharpness (RCAS)", &pp.upscaleSharpness, 0.01f, 0.0f, 1.0f, 0.25f).isItemEdited;
                        }
                        if (UI::DrawFloatControl("Factor", &pp.renderScale, 0.025f, 0.25f, 1.0f, 1.0f))
                        {
                            c.dirty = true;
                            camGraphicsSynced = true;
                        }
                        if (UI::DrawButtonWithColumn("", "Apply"))
                        {
                            m_EditorLayer->GetState().gameplayRequestToResize = true;
                            m_EditorLayer->GetState().editorRequestToResize = true;
                            camGraphicsSynced = true;
                        }
                        ImGui::TreePop();
                    }

                    if (ImGui::TreeNodeEx("Post Processing"))
                    {
                        // Tonemapping, Color Grading & Auto-Exposure
                        if (ImGui::TreeNodeEx("Color Grading & Exposure", ImGuiTreeNodeFlags_DefaultOpen))
                        {
                            const char *tonemapModes[] = { "Reinhard", "Uncharted 2", "ACES Filmic", "AgX", "PBR Neutral" };
                            int currentTonemap = static_cast<int>(pp.tonemapMode);
                            if (UI::DrawComboBox("Tonemap Mode", tonemapModes, std::size(tonemapModes), &currentTonemap))
                            {
                                pp.tonemapMode = static_cast<TonemapMode>(currentTonemap);
                                c.dirty = true;
                            }

                            auto &cg = pp.colorGrading;
                            c.dirty |= UI::DrawSwitch("Enable Color Grading", &cg.enabled).isItemEdited;
                            c.dirty |= UI::DrawFloatControl("Exposure", &cg.exposure, 0.025f, 0.05f, 10.0f, 1.0f).isItemEdited;
                            c.dirty |= UI::DrawFloatControl("Gamma", &cg.gamma, 0.025f, 0.1f, 5.0f, 2.2f).isItemEdited;
                            ImGui::BeginDisabled(!cg.enabled);
                            c.dirty |= UI::DrawFloatControl("Temperature", &cg.temperature, 0.01f, -1.0f, 1.0f, 0.0f).isItemEdited;
                            c.dirty |= UI::DrawFloatControl("Tint", &cg.tint, 0.01f, -1.0f, 1.0f, 0.0f).isItemEdited;
                            c.dirty |= UI::DrawFloatControl("Contrast", &cg.contrast, 0.01f, 0.0f, 2.0f, 1.0f).isItemEdited;
                            c.dirty |= UI::DrawFloatControl("Saturation", &cg.saturation, 0.01f, 0.0f, 2.0f, 1.0f).isItemEdited;
                            c.dirty |= UI::DrawFloatControl("Vibrance", &cg.vibrance, 0.01f, -1.0f, 1.0f, 0.0f).isItemEdited;
                            c.dirty |= UI::DrawColorVec3("Lift (Shadows)", cg.lift);
                            c.dirty |= UI::DrawColorVec3("Gamma (Midtones)", cg.gammaColor);
                            c.dirty |= UI::DrawColorVec3("Gain (Highlights)", cg.gain);
                            ImGui::EndDisabled();

                            auto &ae = pp.autoExposure;
                            ImGui::SeparatorText("Auto Exposure");
                            c.dirty |= UI::DrawSwitch("Enable Auto Exposure", &ae.enabled).isItemEdited;
                            ImGui::BeginDisabled(!ae.enabled);
                            c.dirty |= UI::DrawFloatControl("Min EV", &ae.minEV, 0.1f, -10.0f, 10.0f, -4.0f).isItemEdited;
                            c.dirty |= UI::DrawFloatControl("Max EV", &ae.maxEV, 0.1f, -10.0f, 16.0f, 8.0f).isItemEdited;
                            c.dirty |= UI::DrawFloatControl("Adapt Speed Up", &ae.adaptSpeedUp, 0.1f, 0.1f, 20.0f, 3.0f).isItemEdited;
                            c.dirty |= UI::DrawFloatControl("Adapt Speed Down", &ae.adaptSpeedDown, 0.1f, 0.1f, 20.0f, 1.5f).isItemEdited;
                            c.dirty |= UI::DrawFloatControl("EV Compensation", &ae.exposureCompensation, 0.05f, -6.0f, 6.0f, 0.0f).isItemEdited;
                            ImGui::EndDisabled();

                            ImGui::TreePop();
                        }

                        // Depth of Field
                        c.dirty |= UI::DrawSwitch("Enable DOF", &c.camera.lens.enabledDOF).isItemEdited;
                        ImGui::BeginDisabled(!c.camera.lens.enabledDOF);
                        {
                            c.dirty |= UI::DrawFloatControl("Focal Length", &c.camera.lens.focalLength, 0.1f, 0.0f, FLT_MAX).isItemEdited;
                            c.dirty |= UI::DrawFloatControl("Focal Distance", &c.camera.lens.focalDistance, 0.05f, 0.0f, FLT_MAX).isItemEdited;
                            c.dirty |= UI::DrawFloatControl("fStop", &c.camera.lens.fStop, 0.05f, 0.0f, FLT_MAX).isItemEdited;
                            c.dirty |= UI::DrawFloatControl("Focus Range", &c.camera.lens.focusRange, 0.05f, 0.0f, FLT_MAX).isItemEdited;
                            c.dirty |= UI::DrawFloatControl("Blur Amount", &c.camera.lens.blurAmount, 0.05f, 0.0f, FLT_MAX).isItemEdited;
                        }
                        ImGui::EndDisabled();

                        // Bloom
                        if (UI::DrawSwitch("Enable Bloom", &pp.enableBloom).isItemEdited)
                        {
                            c.dirty = true;
                            camGraphicsSynced = true;
                        }
                        ImGui::BeginDisabled(!pp.enableBloom);
                        {
                            c.dirty |= UI::DrawFloatControl("Bloom Intensity", &pp.bloomIntensity, 0.01f, 0.0f, 100.0f).isItemEdited;
                            c.dirty |= UI::DrawFloatControl("Bloom Threshold", &pp.bloomThreshold, 0.01f, 0.0f, 10.0f).isItemEdited;
                            c.dirty |= UI::DrawFloatControl("Bloom Knee", &pp.bloomKnee, 0.01f, 0.0f, 10.0f).isItemEdited;
                            c.dirty |= UI::DrawFloatControl("Bloom Radius", &pp.bloomRadius, 0.01f, 0.0f, 10.0f).isItemEdited;
                            c.dirty |= UI::DrawIntControl("Bloom Iterations", &pp.bloomIterations, 1.0f, 1, 16).isItemEdited;
                        }
                        ImGui::EndDisabled();

                        // Vignette
                        c.dirty |= UI::DrawSwitch("Enable Vignette", &pp.enableVignette).isItemEdited;
                        ImGui::BeginDisabled(!pp.enableVignette);
                        {
                            c.dirty |= UI::DrawColorVec3("Vignette Color", pp.vignetteColor).isItemEdited;
                            c.dirty |= UI::DrawFloatControl("Vignette Radius", &pp.vignetteRadius, 0.01f, 0.0f, 10.0f).isItemEdited;
                            c.dirty |= UI::DrawFloatControl("Vignette Softness", &pp.vignetteSoftness, 0.01f, 0.0f, 10.0f).isItemEdited;
                            c.dirty |= UI::DrawFloatControl("Vignette Intensity", &pp.vignetteIntensity, 0.01f, 0.0f, 10.0f).isItemEdited;
                        }
                        ImGui::EndDisabled();

                        // Chromatic Aberration
                        c.dirty |= UI::DrawSwitch("Enable Chromatic Aberration", &pp.enableChromAb).isItemEdited;
                        ImGui::BeginDisabled(!pp.enableChromAb);
                        {
                            c.dirty |= UI::DrawFloatControl("Chromatic Aberration Amount", &pp.chromAbAmount, 0.0001f, 0.0f, 0.1f).isItemEdited;
                            c.dirty |= UI::DrawFloatControl("Chromatic Aberration Radial", &pp.chromAbRadial, 0.01f, 0.0f, 10.0f).isItemEdited;
                        }
                        ImGui::EndDisabled();

                        // Ambient Occlusion (NONE / SSAO / GTAO)
                        if (UI::DrawSwitch("Enable Ambient Occlusion", &pp.enableSSAO).isItemEdited)
                        {
                            if (pp.enableSSAO && pp.aoMode == AOMode::Off)
                                pp.aoMode = AOMode::GTAO;
                            c.dirty = true;
                            camGraphicsSynced = true;
                        }
                        ImGui::BeginDisabled(!pp.enableSSAO);
                        {
                            static const char *kAOModes[] = { "None", "SSAO", "GTAO" };
                            auto aoModeIdx = static_cast<int>(pp.aoMode);
                            if (UI::DrawComboBox("AO Mode", kAOModes, IM_ARRAYSIZE(kAOModes), &aoModeIdx))
                            {
                                pp.aoMode = static_cast<AOMode>(std::clamp(aoModeIdx, 0, 2));
                                if (pp.aoMode == AOMode::Off)
                                    pp.enableSSAO = false;
                                c.dirty = true;
                                camGraphicsSynced = true;
                            }
                            c.dirty |= UI::DrawFloatControl("AO Radius", &pp.aoRadius, 0.01f, 0.05f, 2.5f).isItemEdited;
                            c.dirty |= UI::DrawFloatControl("AO Intensity", &pp.aoIntensity, 0.05f, 0.0f, 3.0f).isItemEdited;
                            c.dirty |= UI::DrawFloatControl("AO Power", &pp.aoPower, 0.025f, 0.1f, 5.0f).isItemEdited;
                        }
                        ImGui::EndDisabled();

                        ImGui::TreePop();
                    }

                    if (camGraphicsSynced)
                    {
                        if (auto sr = m_EditorLayer ? m_EditorLayer->GetSceneRenderer() : nullptr)
                        {
                            sr->sceneRenderSettings.SyncFromPostProcessing(c.camera.postProcessing);
                            sr->sceneRenderSettings.SyncToScene(m_Scene, &ctx.scenePanel->GetViewportCamera());
                            m_EditorLayer->GetState().editorRequestToResize = true;
                            m_EditorLayer->GetState().gameplayRequestToResize = true;
                            if (auto proj = m_EditorLayer->GetActiveProject())
                            {
                                sr->sceneRenderSettings.SerializeToFile(proj->GetDirectory() / "GameSettings.ign");
                            }
                        }
                    }

                    ImGui::TreePop();
                }

                if (c.dirty && (ctx.scenePanel && ctx.scenePanel->IsGameplayViewportVisible()))
                {
                    c.camera.UpdateView();
                    c.camera.UpdateProjection(
                        static_cast<uint32_t>(globals::GEditor::GameViewport.max.x),
                        static_cast<uint32_t>(globals::GEditor::GameViewport.max.y));
                    c.dirty = false;
                }
            });
        });

    }
}
