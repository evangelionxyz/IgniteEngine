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
    void RegisterLightingComponentDrawers(InspectorComponentRegistry &registry)
    {
        registry.Register(CompType_WorldEnvironment, "WorldEnvironment", 60, [](InspectorContext &ctx)
        {
            Scene *m_Scene = ctx.scene;
            EditorLayer *m_EditorLayer = ctx.editorLayer;
            Entity selectedEntity = ctx.entity;
            AssetManager *assetManager = ctx.assetManager;
            Project *project = m_EditorLayer ? m_EditorLayer->GetActiveProject().get() : nullptr;
            (void)m_Scene; (void)m_EditorLayer; (void)selectedEntity; (void)assetManager; (void)project;

            ctx.RenderComponent<WorldEnvironment>("World Environment", [ & ]()
            {
                auto &c = selectedEntity.GetComponent<WorldEnvironment>();

                const char *skyTypes[] = { "HDRI", "Procedural Sky" };
                int currentType = static_cast<int>(c.skyType);
                if (UI::DrawComboBox("Sky Type", skyTypes, 2, &currentType))
                {
                    c.skyType = static_cast<SkyType>(currentType);
                    c.dirtyEnvironment = true;
                }

                UI::DrawSwitch("IBL Environment Lighting", &c.enableIBL);
                UI::DrawFloatControl("Exposure", &c.exposure, 0.025f, 0.1f, 4.0f);
                UI::DrawFloatControl("Gamma", &c.gamma, 0.025f, 1.4f, 2.8f);
                UI::DrawFloatControl("Ambient", &c.ambient, 0.025f, 0.0f, FLT_MAX);

                // Fog
                UI::DrawFloatControl("Fog Density", &c.fogDensity, 0.01f, 0.0f, FLT_MAX);
                if (c.fogDensity > 0.0f)
                {
                    UI::DrawColorVec4("Fog Color", c.fogColor);
                    UI::DrawFloatControl("Fog Start", &c.fogStart, 0.1f, 0.0f, FLT_MAX);
                    UI::DrawFloatControl("Fog End", &c.fogEnd, 0.1f, 0.0f, FLT_MAX);
                }

                if (c.skyType == SkyType::HDRI)
                {
                    const bool hasHDR = c.hdrHandle != AssetHandle(0);
                    std::string buttonLabel = hasHDR ? assetManager->GetAssetDisplayName(c.hdrHandle) : "Drag Here";
                    UI::DrawButtonWithColumn("HDR", buttonLabel.c_str(), nullptr, [ & ]()
                    {
                        if (ImGui::BeginDragDropTarget())
                        {
                            if (const ImGuiPayload *payload = ImGui::AcceptDragDropPayload(DND_PAYLOAD_CONTENT_BROWSER_ITEM))
                            {
                                LOG_ASSERT(payload->DataSize == sizeof(AssetHandle), "WRONG ITEM, that should be an asset handle");
                                AssetHandle handle = *static_cast<AssetHandle *>(payload->Data);
                                AssetMetaData metadata = assetManager->GetMetaData(handle);
                                if (metadata.type == AssetType::Texture && metadata.filepath.extension() == ".hdr")
                                {
                                    c.hdrHandle = handle;
                                    c.dirtyEnvironment = true;
                                    c.gpuInitialized = false;
                                }
                            }
                            ImGui::EndDragDropTarget();
                        }

                        if (hasHDR)
                        {
                            ctx.DrawRevealAssetButton(c.hdrHandle, "##RevealHDR");
                            ImGui::SameLine(0.0f, 4.0f);
                            if (UI::IconButton("##ClearHDR", ICON_LC_X, UI::ButtonVariant::Outline, UI::ButtonSize::IconSm, "Clear HDR"))
                            {
                                c.hdrHandle = AssetHandle(0);
                                c.dirtyEnvironment = true;
                                c.gpuInitialized = false;
                            }
                        }
                    });
                }
                else if (c.skyType == SkyType::ProceduralSky)
                {
                    if (ImGui::TreeNodeEx("Atmosphere Parameters", ImGuiTreeNodeFlags_DefaultOpen))
                    {
                        auto &atmo = c.atmosphereParams;
                        bool modified = false;

                        ImGui::TextDisabled("Scattering values use 1e-3 per km units.");
                        modified |= UI::DrawVec3Control("Rayleigh Scattering (x10^-3 / km)", atmo.rayleighScattering);
                        modified |= UI::DrawVec3Control("Mie Scattering (x10^-3 / km)", atmo.mieScattering);
                        modified |= UI::DrawFloatControl("Rayleigh Scale Height (km)", &atmo.rayleighDensityH, 0.025f, 0.1f, 50.0f);
                        modified |= UI::DrawFloatControl("Mie Scale Height (km)", &atmo.mieDensityH, 0.025f, 0.1f, 20.0f);
                        modified |= UI::DrawFloatControl("Mie Anisotropy (g)", &atmo.mieG, 0.01f, 0.0f, 0.99f);
                        modified |= UI::DrawFloatControl("Planet Radius (km)", &atmo.planetRadius, 10.0f, 100.0f, 100000.0f);
                        modified |= UI::DrawFloatControl("Atmosphere Radius (km)", &atmo.atmosphereRadius, 10.0f, 100.0f, 100000.0f);

                        if (UI::DrawColorVec3("Ground Albedo", atmo.groundAlbedo))
                        {
                            modified = true;
                        }

                        if (UI::Button("Reset to Earth Default", UI::ButtonVariant::Outline, UI::ButtonSize::Small, ImVec2(-1.0f, 22.0f), ICON_LC_ROTATE_CCW))
                        {
                            atmo = AtmosphereParams();
                            modified = true;
                        }

                        if (modified && c.environment && c.environment->GetProceduralSky())
                        {
                            c.environment->GetProceduralSky()->MarkDirty();
                        }

                        ImGui::TreePop();
                    }
                }

                if (ImGui::TreeNodeEx("Volumetric Fog & Light Shafts"))
                {
                    auto &vf = c.volumetricFog;
                    UI::DrawSwitch("Enable Volumetric Fog", &vf.enabled);
                    ImGui::BeginDisabled(!vf.enabled);
                    UI::DrawColorVec3("Fog Albedo", vf.albedo);
                    UI::DrawFloatControl("Density", &vf.density, 0.002f, 0.0f, 1.0f);
                    UI::DrawFloatControl("Scattering", &vf.scattering, 0.02f, 0.0f, 4.0f);
                    UI::DrawFloatControl("Absorption", &vf.absorption, 0.02f, 0.0f, 4.0f);
                    UI::DrawFloatControl("Anisotropy (g)", &vf.anisotropy, 0.02f, -0.9f, 0.9f);
                    UI::DrawFloatControl("Height Falloff", &vf.heightFalloff, 0.01f, 0.0f, 4.0f);
                    UI::DrawFloatControl("Height Offset", &vf.heightOffset, 0.25f, -500.0f, 500.0f);
                    UI::DrawFloatControl("Max Distance", &vf.maxDistance, 2.0f, 10.0f, 1000.0f);
                    UI::DrawFloatControl("Light Shaft Intensity", &vf.lightShaftIntensity, 0.05f, 0.0f, 8.0f);
                    UI::DrawFloatControl("Temporal Blend", &vf.temporalBlend, 0.01f, 0.0f, 0.98f);
                    ImGui::EndDisabled();
                    ImGui::TreePop();
                }

                if (ImGui::TreeNodeEx("Volumetric Clouds"))
                {
                    auto &vc = c.volumetricClouds;
                    UI::DrawSwitch("Enable Volumetric Clouds", &vc.enabled);
                    ImGui::BeginDisabled(!vc.enabled);
                    UI::DrawColorVec3("Cloud Color", vc.cloudColor);
                    UI::DrawFloatControl("Coverage", &vc.coverage, 0.01f, 0.0f, 1.0f);
                    UI::DrawFloatControl("Density", &vc.density, 0.002f, 0.0f, 0.5f);
                    UI::DrawFloatControl("Bottom Altitude", &vc.cloudBottomAltitude, 5.0f, 10.0f, 5000.0f);
                    UI::DrawFloatControl("Top Altitude", &vc.cloudTopAltitude, 5.0f, 50.0f, 10000.0f);
                    UI::DrawFloatControl("Scale", &vc.scale, 0.0001f, 0.0001f, 0.02f);
                    UI::DrawFloatControl("Detail Scale", &vc.detailScale, 0.0005f, 0.0005f, 0.05f);
                    UI::DrawFloatControl("Wind Speed", &vc.windSpeed, 0.25f, 0.0f, 100.0f);
                    UI::DrawFloatControl("Wind Dir X", &vc.windDirection.x, 0.05f, -1.0f, 1.0f);
                    UI::DrawFloatControl("Wind Dir Z", &vc.windDirection.y, 0.05f, -1.0f, 1.0f);
                    UI::DrawFloatControl("Silver Lining", &vc.silverLiningIntensity, 0.05f, 0.0f, 5.0f);
                    UI::DrawFloatControl("Ambient Intensity", &vc.ambientIntensity, 0.02f, 0.0f, 2.0f);
                    UI::DrawFloatControl("Max Distance", &vc.maxDistance, 100.0f, 500.0f, 50000.0f);
                    UI::DrawFloatControl("Temporal Blend", &vc.temporalBlend, 0.01f, 0.0f, 0.95f);
                    ImGui::EndDisabled();
                    ImGui::TreePop();
                }
            });
        });

        registry.Register(CompType_DirectionalLight, "DirectionalLight", 70, [](InspectorContext &ctx)
        {
            Scene *m_Scene = ctx.scene;
            EditorLayer *m_EditorLayer = ctx.editorLayer;
            Entity selectedEntity = ctx.entity;
            AssetManager *assetManager = ctx.assetManager;
            Project *project = m_EditorLayer ? m_EditorLayer->GetActiveProject().get() : nullptr;
            (void)m_Scene; (void)m_EditorLayer; (void)selectedEntity; (void)assetManager; (void)project;

            ctx.RenderComponent<DirectionalLightComponent>("Directional Light", [ & ]()
            {
                auto &c = selectedEntity.GetComponent<DirectionalLightComponent>();
                auto &tr = selectedEntity.GetComponent<TransformComponent>();

                UI::DrawColorVec4("Color", c.color);
                UI::DrawFloatControl("Intensity", &c.intensity, 0.01f, 0.0f, 100.0f);
                UI::DrawFloatControl("Angular Radius", &c.angularRadius, 0.01f, 0.0f, 45.0f);

                const glm::vec3 sunDirection = glm::normalize(tr.world.rotation * glm::vec3(0.0f, 0.0f, 1.0f));
                const float azimuth = std::atan2(sunDirection.x, sunDirection.z);
                const float elevation = std::asin(glm::clamp(sunDirection.y, -1.0f, 1.0f));

                ImGui::TextDisabled("Azimuth: %.3f rad", azimuth);
                ImGui::TextDisabled("Elevation: %.3f rad", elevation);

                ImGui::SeparatorText("Shadow");
                UI::DrawSwitch("Cascade Shadow", &c.cascadeShadow);
                UI::DrawSwitch("Bake Indirect", &c.bakeIndirect);

                ImGui::BeginDisabled(!c.cascadeShadow);
                {
                    UI::DrawSwitch("Soft Shadow Maps", &c.softShadows);
                    UI::DrawFloatControl("Strength", &c.shadowStrength, 0.01f, 0.0f, 1.0f);
                    UI::DrawFloatControl("Min Bias", &c.shadowMinBias, 0.0001f, 0.0f, 0.1f);
                    UI::DrawFloatControl("Max Bias", &c.shadowMaxBias, 0.0001f, 0.0f, 0.1f);
                    UI::DrawFloatControl("PCF Radius", &c.pcfRadius, 0.01f, 0.0f, 8.0f);
                    UI::DrawFloatControl("Shadow Distance", &c.shadowDistance, 1.0f, 10.0f, 2000.0f);

                    static const char *resolutionLabels[] =
                    {
                        "Low - 512px",
                        "Medium - 1024px",
                        "High - 2048px",
                        "Ultra - 4096px",
                        "Ultimate - 8192px"
                    };

                    if (UI::DrawComboBox("Resolution", resolutionLabels, IM_ARRAYSIZE(resolutionLabels), &c.shadowResolution))
                    {
                        if (auto sr = m_EditorLayer ? m_EditorLayer->GetSceneRenderer() : nullptr)
                        {
                            sr->sceneRenderSettings.SyncFromDirectionalLight(c.shadowResolution);
                            if (auto proj = m_EditorLayer->GetActiveProject())
                            {
                                sr->sceneRenderSettings.SerializeToFile(proj->GetDirectory() / "GameSettings.ign");
                            }
                        }
                    }
                }
                ImGui::EndDisabled();
            });
        });

        registry.Register(CompType_PointLight, "PointLight", 80, [](InspectorContext &ctx)
        {
            Scene *m_Scene = ctx.scene;
            EditorLayer *m_EditorLayer = ctx.editorLayer;
            Entity selectedEntity = ctx.entity;
            AssetManager *assetManager = ctx.assetManager;
            Project *project = m_EditorLayer ? m_EditorLayer->GetActiveProject().get() : nullptr;
            (void)m_Scene; (void)m_EditorLayer; (void)selectedEntity; (void)assetManager; (void)project;

            ctx.RenderComponent<PointLightComponent>("Point Light", [ & ]()
            {
                auto &c = selectedEntity.GetComponent<PointLightComponent>();

                UI::DrawSwitch("Enabled", &c.enabled);
                UI::DrawSwitch("Bake Indirect", &c.bakeIndirect);
                UI::DrawColorVec4("Color", c.color);
                UI::DrawFloatControl("Intensity", &c.intensity, 0.01f, 0.0f, 100.0f);
                UI::DrawFloatControl("Range", &c.range, 0.1f, 0.0f, 1000.0f);

                ImGui::SeparatorText("Attenuation");
                UI::DrawFloatControl("Constant", &c.constantAttenuation, 0.01f, 0.0f, 10.0f);
                UI::DrawFloatControl("Linear", &c.linearAttenuation, 0.001f, 0.0f, 10.0f);
                UI::DrawFloatControl("Quadratic", &c.quadraticAttenuation, 0.0001f, 0.0f, 10.0f);

                ImGui::SeparatorText("Shadow");
                UI::DrawSwitch("Cast Shadow", &c.castShadow);
                ImGui::BeginDisabled(!c.castShadow);
                UI::DrawSwitch("Bake Static Shadow", &c.bakeStaticShadow);
                UI::DrawSwitch("Soft Shadows", &c.softShadows);
                UI::DrawFloatControl("Shadow Strength", &c.shadowStrength, 0.01f, 0.0f, 1.0f);
                UI::DrawFloatControl("Shadow Bias", &c.shadowBias, 0.0005f, 0.0f, 0.1f);
                UI::DrawFloatControl("PCF Radius", &c.pcfRadius, 0.001f, 0.0f, 0.15f);
                ImGui::EndDisabled();
            });
        });

        registry.Register(CompType_SpotLight, "SpotLight", 90, [](InspectorContext &ctx)
        {
            Scene *m_Scene = ctx.scene;
            EditorLayer *m_EditorLayer = ctx.editorLayer;
            Entity selectedEntity = ctx.entity;
            AssetManager *assetManager = ctx.assetManager;
            Project *project = m_EditorLayer ? m_EditorLayer->GetActiveProject().get() : nullptr;
            (void)m_Scene; (void)m_EditorLayer; (void)selectedEntity; (void)assetManager; (void)project;

            ctx.RenderComponent<SpotLightComponent>("Spot Light", [ & ]()
            {
                auto &c = selectedEntity.GetComponent<SpotLightComponent>();

                UI::DrawSwitch("Enabled", &c.enabled);
                UI::DrawSwitch("Bake Indirect", &c.bakeIndirect);
                UI::DrawColorVec4("Color", c.color);
                UI::DrawFloatControl("Intensity", &c.intensity, 0.01f, 0.0f, 100.0f);
                UI::DrawFloatControl("Range", &c.range, 0.1f, 0.0f, 1000.0f);

                ImGui::SeparatorText("Attenuation");
                UI::DrawFloatControl("Constant", &c.constantAttenuation, 0.01f, 0.0f, 10.0f);
                UI::DrawFloatControl("Linear", &c.linearAttenuation, 0.001f, 0.0f, 10.0f);
                UI::DrawFloatControl("Quadratic", &c.quadraticAttenuation, 0.0001f, 0.0f, 10.0f);

                ImGui::SeparatorText("Cone angles");
                UI::DrawFloatControl("Inner Angle", &c.innerConeAngle, 0.1f, 0.0f, 90.0f);
                UI::DrawFloatControl("Outer Angle", &c.outerConeAngle, 0.1f, 0.0f, 90.0f);

                ImGui::SeparatorText("Shadow");
                UI::DrawSwitch("Cast Shadow", &c.castShadow);
                ImGui::BeginDisabled(!c.castShadow);
                UI::DrawSwitch("Bake Static Shadow", &c.bakeStaticShadow);
                UI::DrawSwitch("Soft Shadows", &c.softShadows);
                UI::DrawFloatControl("Shadow Strength", &c.shadowStrength, 0.01f, 0.0f, 1.0f);
                UI::DrawFloatControl("Shadow Bias", &c.shadowBias, 0.0005f, 0.0f, 0.1f);
                UI::DrawFloatControl("PCF Radius", &c.pcfRadius, 0.001f, 0.0f, 0.15f);
                ImGui::EndDisabled();
            });
        });

        registry.Register(CompType_IrradianceVolume, "IrradianceVolume", 100, [](InspectorContext &ctx)
        {
            Scene *m_Scene = ctx.scene;
            EditorLayer *m_EditorLayer = ctx.editorLayer;
            Entity selectedEntity = ctx.entity;
            AssetManager *assetManager = ctx.assetManager;
            Project *project = m_EditorLayer ? m_EditorLayer->GetActiveProject().get() : nullptr;
            (void)m_Scene; (void)m_EditorLayer; (void)selectedEntity; (void)assetManager; (void)project;

            ctx.RenderComponent<IrradianceVolumeComponent>("Irradiance Volume", [ & ]()
            {
                auto &c = selectedEntity.GetComponent<IrradianceVolumeComponent>();
                const auto &tr = selectedEntity.GetComponent<TransformComponent>();

                UI::DrawVec3Control("Half Extents", c.extents, 0.1f, 10.0f);
                UI::DrawFloatControl("Probe Spacing (m)", &c.spacing, 0.05f, 0.25f, 16.0f);
                UI::DrawIntControl("Bounces", &c.bounces, 1, 1, 4);
                UI::DrawIntControl("Capture Resolution", &c.captureResolution, 1, 16, 128);
                UI::DrawIntControl("SH Order (1-2)", &c.shOrder, 1, 1, 2);

                const char *modeNames[] = { "Off", "Fast", "Leak Resistant" };
                int modeIdx = std::clamp(c.runtimeMode, 0, 2);
                if (UI::DrawComboBox("Runtime Mode", modeNames, 3, &modeIdx))
                {
                    c.runtimeMode = modeIdx;
                }
                UI::DrawSwitch("Sky Visibility Split", &c.skyVisibilitySplit);

                ImGui::SeparatorText("Real-Time Dynamic GI (DDGI Relight)");
                UI::DrawSwitch("Dynamic Probe Relight", &c.dynamicRelight);
                ImGui::BeginDisabled(!c.dynamicRelight);
                int probesPerFrame = static_cast<int>(c.relightProbesPerFrame);
                if (UI::DrawIntControl("Probes / Frame", &probesPerFrame, 1, 1, 32))
                    c.relightProbesPerFrame = static_cast<uint32_t>(std::clamp(probesPerFrame, 1, 32));
                UI::DrawFloatControl("Temporal Hysteresis", &c.relightHysteresis, 0.01f, 0.0f, 0.99f);
                ImGui::EndDisabled();

                UI::DrawFloatControl("Normal Bias", &c.normalBias, 0.01f, 0.0f, 2.0f);
                UI::DrawFloatControl("View Bias", &c.viewBias, 0.01f, 0.0f, 2.0f);
                UI::DrawFloatControl("Edge Fade (m)", &c.edgeFade, 0.05f, 0.0f, 32.0f);
                UI::DrawFloatControl("Intensity", &c.intensity, 0.05f, 0.0f, 10.0f);
                UI::DrawIntControl("Priority", &c.priority, 1, -100, 100);

                const glm::vec3 halfExt = glm::max(glm::abs(c.extents * tr.world.scale), glm::vec3(0.5f));
                const float safeSpacing = std::max(c.spacing, 0.25f);
                const glm::ivec3 estDims = glm::clamp(
                    glm::ivec3(glm::ceil((halfExt * 2.0f) / safeSpacing)) + glm::ivec3(1),
                    glm::ivec3(2, 2, 2),
                    glm::ivec3(64, 32, 64));
                ImGui::Text("Probe Grid: %dx%dx%d (%d probes)",
                    estDims.x, estDims.y, estDims.z, estDims.x * estDims.y * estDims.z);
                ImGui::TextWrapped("Baked File: %s", c.bakedAssetPath.empty() ? "(not baked)" : c.bakedAssetPath.c_str());
                const uint64_t currentBakeHash = ComputeSceneBakeHash(m_Scene);
                const bool bakeOutOfDate = c.bakeHash == 0 || c.bakeHash != currentBakeHash;
                ImGui::TextColored(bakeOutOfDate ? ImVec4(1.0f, 0.55f, 0.2f, 1.0f) : ImVec4(0.35f, 0.9f, 0.4f, 1.0f),
                    bakeOutOfDate ? "GI out of date" : "GI up to date");
            });
        });

        registry.Register(CompType_ReflectionProbe, "ReflectionProbe", 110, [](InspectorContext &ctx)
        {
            Scene *m_Scene = ctx.scene;
            EditorLayer *m_EditorLayer = ctx.editorLayer;
            Entity selectedEntity = ctx.entity;
            AssetManager *assetManager = ctx.assetManager;
            Project *project = m_EditorLayer ? m_EditorLayer->GetActiveProject().get() : nullptr;
            (void)m_Scene; (void)m_EditorLayer; (void)selectedEntity; (void)assetManager; (void)project;

            ctx.RenderComponent<ReflectionProbeComponent>("Reflection Probe", [ & ]()
            {
                auto &c = selectedEntity.GetComponent<ReflectionProbeComponent>();
                UI::DrawVec3Control("Influence Extents", c.influenceExtents, 0.1f, 5.0f);
                UI::DrawVec3Control("Projection Extents", c.projectionExtents, 0.1f, 5.0f);
                if (UI::Button("Fit Projection to Influence", UI::ButtonVariant::Outline, UI::ButtonSize::Small, ImVec2(-1.0f, 22.0f)))
                {
                    c.projectionExtents = c.influenceExtents;
                }
                UI::DrawVec3Control("Capture Offset", c.captureOffset, 0.05f, 0.0f);
                UI::DrawFloatControl("Blend Distance (m)", &c.blendDistance, 0.05f, 0.0f, 32.0f);
                UI::DrawFloatControl("Exclude Self Radius (m)", &c.excludeRadius, 0.05f, 0.0f, 10.0f);
                UI::DrawIntControl("Resolution", &c.resolution, 16, 32, 256);
                UI::DrawIntControl("Priority", &c.priority, 1, -100, 100);
                UI::DrawFloatControl("Intensity", &c.intensity, 0.05f, 0.0f, 10.0f);
                UI::DrawSwitch("Box Projection", &c.boxProjection);
                UI::DrawSwitch("Normalize To GI", &c.normalize);
                if (c.normalize)
                {
                    UI::DrawFloatControl("Normalization Strength", &c.normalizationStrength, 0.05f, 0.0f, 1.0f);
                }
                ImGui::TextWrapped("Baked Cube: %s", c.bakedAssetPath.empty() ? "(not baked)" : c.bakedAssetPath.c_str());

                bool hasBakedFile = false;
                if (!c.bakedAssetPath.empty())
                {
                    std::filesystem::path resolved(c.bakedAssetPath);
                    if (resolved.is_relative() && m_Scene && m_Scene->GetProject())
                    {
                        resolved = m_Scene->GetProject()->GetDirectory() / resolved;
                    }
                    std::error_code ec;
                    hasBakedFile = std::filesystem::exists(resolved, ec);
                }
                const uint64_t sceneHash = ComputeSceneBakeHash(m_Scene);
                const bool upToDate = hasBakedFile && c.bakeHash != 0 && c.bakeHash == sceneHash;
                ImGui::TextColored(upToDate ? ImVec4(0.35f, 0.9f, 0.4f, 1.0f) : ImVec4(1.0f, 0.55f, 0.2f, 1.0f),
                    upToDate ? "Reflection probe up to date" : (hasBakedFile ? "Reflection probe out of date" : "Reflection probe not baked"));
            });
        });

        registry.Register(CompType_Decal, "Decal", 115, [](InspectorContext &ctx)
        {
            Entity selectedEntity = ctx.entity;
            AssetManager *assetManager = ctx.assetManager;
            ctx.RenderComponent<DecalComponent>("Decal", [&]()
            {
                auto &c = selectedEntity.GetComponent<DecalComponent>();
                UI::DrawSwitch("Visible", &c.visible);
                UI::DrawColorVec4("Tint", c.tint);
                UI::DrawVec3Control("Box Extents", c.boxExtents, 0.05f, 1.0f);
                UI::DrawFloatControl("Opacity", &c.opacity, 0.01f, 0.0f, 1.0f);
                UI::DrawFloatControl("Angle Fade", &c.angleFadeThreshold, 0.01f, 0.0f, 1.0f);
                UI::DrawFloatControl("Roughness Override", &c.roughnessOverride, 0.02f, -1.0f, 1.0f);
                UI::DrawFloatControl("Metallic Override", &c.metallicOverride, 0.02f, -1.0f, 1.0f);
                UI::DrawIntControl("Sort Priority", &c.sortPriority, 1, -100, 100);

                if (assetManager)
                {
                    ctx.DrawAssetSlotWithThumbnail("Albedo Map", c.albedoTexture, "Drag Texture Here",
                        ICON_LC_IMAGE, UI::Accent::Material,
                        [&](AssetHandle h) { if (assetManager->GetAssetType(h) == AssetType::Texture) c.albedoTexture = h; },
                        [&]() { c.albedoTexture = AssetHandle(0); }, "Clear Albedo", "decal_albedo");
                    ctx.DrawAssetSlotWithThumbnail("Normal Map", c.normalTexture, "Drag Texture Here",
                        ICON_LC_IMAGE, UI::Accent::Material,
                        [&](AssetHandle h) { if (assetManager->GetAssetType(h) == AssetType::Texture) c.normalTexture = h; },
                        [&]() { c.normalTexture = AssetHandle(0); }, "Clear Normal", "decal_normal");
                }
            });
        });

    }
}
