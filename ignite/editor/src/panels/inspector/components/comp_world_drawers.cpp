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
    void RegisterWorldComponentDrawers(InspectorComponentRegistry &registry)
    {
        registry.Register(CompType_Terrain, "Terrain", 360, [](InspectorContext &ctx)
        {
            Scene *m_Scene = ctx.scene;
            EditorLayer *m_EditorLayer = ctx.editorLayer;
            Entity selectedEntity = ctx.entity;
            AssetManager *assetManager = ctx.assetManager;
            Project *project = m_EditorLayer ? m_EditorLayer->GetActiveProject().get() : nullptr;
            (void)m_Scene; (void)m_EditorLayer; (void)selectedEntity; (void)assetManager; (void)project;

            ctx.RenderComponent<TerrainComponent>("Terrain", [ & ]()
            {
                auto &c = selectedEntity.GetComponent<TerrainComponent>();
                TerrainComponent compBefore = c;

                bool rebuildGPU = false;
                const bool hasExternalHeightmap = c.heightmapHandle != AssetHandle(0);

                if (ImGui::TreeNodeEx("Heightmap", ImGuiTreeNodeFlags_DefaultOpen))
                {
                    std::string label = assetManager->GetAssetDisplayName(c.heightmapHandle);
                    if (label.empty())
                    {
                        label = "None (Embedded / Procedural)";
                    }

                    UI::DrawButtonWithColumn("Heightmap Data / Texture", label.c_str(), nullptr, [ & ]()
                    {
                        if (ImGui::BeginDragDropTarget())
                        {
                            if (const ImGuiPayload *payload = ImGui::AcceptDragDropPayload(DND_PAYLOAD_CONTENT_BROWSER_ITEM))
                            {
                                LOG_ASSERT(payload->DataSize == sizeof(AssetHandle), "WRONG ITEM, that should be an asset handle");
                                AssetHandle handle = *static_cast<AssetHandle *>(payload->Data);
                                AssetMetaData metadata = assetManager->GetMetaData(handle);
                                if (metadata.type == AssetType::Terrain)
                                {
                                    c.heightmapHandle = handle;
                                    auto asset = assetManager->GetAsset<TerrainData>(handle);
                                    if (asset)
                                    {
                                        c.data = asset;
                                        c.resolution = asset->resolution;
                                        c.worldSize = asset->worldSize;
                                        c.maxHeight = asset->maxHeight;
                                    }
                                    rebuildGPU = true;
                                }
                                else if (metadata.type == AssetType::Texture)
                                {
                                    c.heightmapHandle = handle;
                                    if (!c.data) c.data = CreateRef<TerrainData>();
                                    c.data->LoadFromTexture(handle);
                                    c.resolution = c.data->resolution;
                                    rebuildGPU = true;
                                }
                            }
                            ImGui::EndDragDropTarget();
                        }

                        if (hasExternalHeightmap)
                        {
                            ctx.DrawRevealAssetButton(c.heightmapHandle, "##RevealHeightmap");
                            ImGui::SameLine(0.0f, 4.0f);
                            if (UI::IconButton("##ClearHeightmap", ICON_LC_X, UI::ButtonVariant::Outline, UI::ButtonSize::IconSm, "Clear Heightmap"))
                            {
                                c.heightmapHandle = AssetHandle(0);
                                rebuildGPU = true;
                            }
                        }
                    });

                    ImGui::TreePop();
                }

                if (ImGui::TreeNodeEx("Properties", ImGuiTreeNodeFlags_DefaultOpen))
                {
                    if (hasExternalHeightmap)
                    {
                        ImGui::BeginDisabled();
                    }

                    int res = static_cast<int>(c.resolution);
                    if (UI::DrawIntControl("Resolution", &res, 1, 16, 4096))
                    {
                        c.resolution = static_cast<uint32_t>(std::clamp(res, 16, 4096));
                        if (!c.data)
                        {
                            c.data = CreateRef<TerrainData>();
                        }
                        c.data->InitFlat(c.resolution, c.worldSize, c.maxHeight);
                        rebuildGPU = true;
                    }

                    if (hasExternalHeightmap)
                    {
                        ImGui::EndDisabled();
                    }

                    if (UI::DrawFloatControl("World Size", &c.worldSize, 1.0f, 1.0f, 10000.0f))
                    {
                        if (c.data)
                        {
                            c.data->worldSize = c.worldSize;
                        }
                        rebuildGPU = true;
                    }

                    if (UI::DrawFloatControl("Max Height", &c.maxHeight, 1.0f, 0.0f, 5000.0f))
                    {
                        if (c.data)
                        {
                            c.data->maxHeight = c.maxHeight;
                        }
                        rebuildGPU = true;
                    }

                    int chunkCount = static_cast<int>(c.chunkCount);
                    if (UI::DrawIntControl("Chunk Count", &chunkCount, 1, 1, 64))
                    {
                        c.chunkCount = static_cast<uint32_t>(std::max(1, chunkCount));
                        rebuildGPU = true;
                    }

                    int lodLevels = static_cast<int>(c.lodLevels);
                    if (UI::DrawIntControl("LOD Levels", &lodLevels, 1, 1, 10))
                    {
                        c.lodLevels = static_cast<uint32_t>(std::max(1, lodLevels));
                        rebuildGPU = true;
                    }

                    if (hasExternalHeightmap)
                    {
                        ImGui::BeginDisabled();
                    }

                    if (UI::Button("Rebuild Flat Terrain", UI::ButtonVariant::Outline, UI::ButtonSize::Small, ImVec2(-1.0f, 22.0f), ICON_LC_REFRESH_CW))
                    {
                        if (!c.data)
                        {
                            c.data = CreateRef<TerrainData>();
                        }
                        c.data->InitFlat(c.resolution, c.worldSize, c.maxHeight);
                        rebuildGPU = true;
                    }

                    UI::DrawFloatControl("Noise Frequency", &c.noiseFrequency, 0.05f, 0.001f, 5.0f);
                    UI::DrawIntControl("Noise Seed", &c.noiseSeed, 1, 0, 99999);

                    if (UI::Button("Generate Noise Terrain", UI::ButtonVariant::Secondary, UI::ButtonSize::Small, ImVec2(-1.0f, 22.0f), ICON_LC_SPARKLES))
                    {
                        TerrainBuilder::GenerateProcedural(c, c.noiseFrequency, c.noiseSeed);
                        rebuildGPU = true;
                    }

                    if (hasExternalHeightmap)
                    {
                        ImGui::EndDisabled();
                    }

                    ImGui::TreePop();
                }

                if (ImGui::TreeNodeEx("Renderer", ImGuiTreeNodeFlags_DefaultOpen))
                {
                    const bool isMaterialLoaded = c.materialHandle != AssetHandle(0);
                    std::string label = assetManager->GetAssetDisplayName(c.materialHandle);
                    UI::DrawButtonWithColumn("Material", label.c_str(), nullptr, [ & ]()
                    {
                        if (ImGui::BeginDragDropTarget())
                        {
                            if (const ImGuiPayload *payload = ImGui::AcceptDragDropPayload(DND_PAYLOAD_CONTENT_BROWSER_ITEM))
                            {
                                LOG_ASSERT(payload->DataSize == sizeof(AssetHandle), "WRONG ITEM, that should be an asset handle");
                                AssetHandle handle = *static_cast<AssetHandle *>(payload->Data);
                                AssetMetaData metadata = assetManager->GetMetaData(handle);
                                if (metadata.type == AssetType::Material)
                                {
                                    c.materialHandle = handle;
                                    c.dirty = true;
                                }
                            }
                            ImGui::EndDragDropTarget();
                        }

                        if (isMaterialLoaded)
                        {
                            ctx.DrawRevealAssetButton(c.materialHandle, "##RevealTerrainMat");
                            ImGui::SameLine(0.0f, 4.0f);
                            if (UI::IconButton("##ClearMaterial", ICON_LC_X, UI::ButtonVariant::Outline, UI::ButtonSize::IconSm, "Clear Material"))
                            {
                                c.materialHandle = AssetHandle(0);
                                c.dirty = true;
                            }
                        }
                    });

                    ImGui::TreePop();
                }

                if (c.data && ImGui::TreeNodeEx("Layers & Auto-Texturing", ImGuiTreeNodeFlags_None))
                {
                    UI::DrawFloatControl("Auto-Rule Blend", &c.autoRuleBlend, 0.02f, 0.0f, 1.0f);

                    if (c.data->layers.size() < kMaxTerrainLayers)
                    {
                        if (UI::Button("Add Layer", UI::ButtonVariant::Outline, UI::ButtonSize::Small, ImVec2(110.0f, 22.0f), ICON_LC_PLUS))
                        {
                            TerrainLayer nl;
                            nl.name = "Layer " + std::to_string(c.data->layers.size());
                            c.data->layers.push_back(nl);
                            c.data->dirty = true;
                        }
                        ImGui::SameLine(0.0f, 6.0f);
                    }
                    if (UI::Button("Bake Rules to Splat", UI::ButtonVariant::Secondary, UI::ButtonSize::Small, ImVec2(160.0f, 22.0f), ICON_LC_PAINTBRUSH))
                    {
                        TerrainBuilder::BakeAutoRulesToSplat(*c.data);
                    }

                    auto drawTexSlot = [&](const char *slotLabel, AssetHandle &handle, const char *idSuffix)
                    {
                        std::string texName = assetManager->GetAssetDisplayName(handle);
                        if (texName.empty()) texName = "None";
                        UI::DrawButtonWithColumn(slotLabel, texName.c_str(), nullptr, [&]()
                        {
                            if (ImGui::BeginDragDropTarget())
                            {
                                if (const ImGuiPayload *payload = ImGui::AcceptDragDropPayload(DND_PAYLOAD_CONTENT_BROWSER_ITEM))
                                {
                                    AssetHandle h = *static_cast<AssetHandle *>(payload->Data);
                                    if (assetManager->GetMetaData(h).type == AssetType::Texture)
                                    {
                                        handle = h;
                                        c.data->dirty = true;
                                    }
                                }
                                ImGui::EndDragDropTarget();
                            }
                            if (handle != AssetHandle(0))
                            {
                                ImGui::SameLine(0.0f, 4.0f);
                                std::string btnId = std::string("##Clear") + idSuffix;
                                if (UI::IconButton(btnId.c_str(), ICON_LC_X, UI::ButtonVariant::Outline, UI::ButtonSize::IconSm, "Clear"))
                                {
                                    handle = AssetHandle(0);
                                    c.data->dirty = true;
                                }
                            }
                        });
                    };

                    int removeIdx = -1;
                    for (size_t li = 0; li < c.data->layers.size(); ++li)
                    {
                        auto &layer = c.data->layers[li];
                        ImGui::PushID(static_cast<int>(li));
                        const std::string header = "[" + std::to_string(li) + "] " + layer.name;
                        if (ImGui::TreeNode(header.c_str()))
                        {
                            UI::DrawColorVec4("Tint", layer.tint);
                            UI::DrawFloatControl("UV Scale", &layer.uvScale, 0.5f, 0.1f, 256.0f);
                            UI::DrawFloatControl("Triplanar Threshold", &layer.triplanarThreshold, 0.02f, 0.0f, 1.0f);
                            UI::DrawFloatControl("Height Contrast", &layer.heightContrast, 0.02f, 0.0f, 2.0f);

                            drawTexSlot("Albedo", layer.albedoHandle, "Alb");
                            drawTexSlot("Normal", layer.normalHandle, "Nrm");
                            drawTexSlot("ORM (AO/Rough/H)", layer.ormHandle, "Orm");

                            ImGui::SeparatorText("Slope / Height Rules");
                            UI::DrawFloatControl("Rule Weight", &layer.rule.ruleWeight, 0.02f, 0.0f, 2.0f);
                            UI::DrawFloatControl("Min Slope (deg)", &layer.rule.minSlopeDeg, 1.0f, 0.0f, 90.0f);
                            UI::DrawFloatControl("Max Slope (deg)", &layer.rule.maxSlopeDeg, 1.0f, 0.0f, 90.0f);
                            UI::DrawFloatControl("Slope Blend (deg)", &layer.rule.slopeBlendDeg, 0.5f, 0.0f, 45.0f);
                            UI::DrawFloatControl("Min Height (0-1)", &layer.rule.minHeightNorm, 0.02f, 0.0f, 1.0f);
                            UI::DrawFloatControl("Max Height (0-1)", &layer.rule.maxHeightNorm, 0.02f, 0.0f, 1.0f);
                            UI::DrawFloatControl("Height Blend", &layer.rule.heightBlend, 0.01f, 0.0f, 0.5f);
                            UI::DrawFloatControl("Noise Breakup", &layer.rule.noiseBreakup, 0.02f, 0.0f, 1.0f);
                            UI::DrawFloatControl("Priority", &layer.rule.priority, 0.1f, 0.0f, 10.0f);

                            if (c.data->layers.size() > 1 && UI::Button("Remove Layer", UI::ButtonVariant::Outline, UI::ButtonSize::Small, ImVec2(-1.0f, 22.0f), ICON_LC_TRASH_2))
                            {
                                removeIdx = static_cast<int>(li);
                            }
                            ImGui::TreePop();
                        }
                        ImGui::PopID();
                    }

                    if (removeIdx >= 0 && removeIdx < static_cast<int>(c.data->layers.size()))
                    {
                        c.data->layers.erase(c.data->layers.begin() + removeIdx);
                        c.data->dirty = true;
                    }

                    ImGui::TreePop();
                }

                if (ImGui::TreeNodeEx("LOD, Culling & Streaming", ImGuiTreeNodeFlags_None))
                {
                    UI::DrawFloatControl("LOD Max Pixel Error", &c.lodMaxPixelError, 0.25f, 0.25f, 32.0f);
                    UI::DrawFloatControl("LOD Bias", &c.lodBias, 0.1f, -4.0f, 4.0f);
                    UI::DrawFloatControl("Skirt Depth", &c.skirtDepth, 0.25f, 0.0f, 50.0f);
                    UI::DrawFloatControl("Max Visible Distance", &c.maxVisibleDistance, 25.0f, 50.0f, 20000.0f);
                    UI::DrawSwitch("Frustum Culling", &c.enableFrustumCulling);
                    UI::DrawSwitch("Horizon Culling", &c.enableHorizonCulling);
                    UI::DrawSwitch("Max-Z Hi-Z Culling", &c.enableHiZCulling);
                    UI::DrawSwitch("Tile Streaming (4k)", &c.enableTileStreaming);
                    UI::DrawSwitch("Runtime Virtual Texture (RVT)", &c.enableRVT);
                    UI::DrawSwitch("Foliage Scattering", &c.foliageEnabled);

                    if (auto *sr = m_Scene ? m_Scene->GetSceneRenderer() : nullptr)
                    {
                        const auto &st = sr->GetLastFramePacket().stats;
                        ImGui::TextDisabled("Chunks Drawn: %u | Culled: %u | Tris: %u",
                            st.terrainChunksDrawn, st.terrainChunksCulled, st.terrainTrianglesDrawn);
                        ImGui::TextDisabled("LODs [0..4]: %u / %u / %u / %u / %u",
                            st.terrainChunksPerLod[0], st.terrainChunksPerLod[1], st.terrainChunksPerLod[2],
                            st.terrainChunksPerLod[3], st.terrainChunksPerLod[4]);
                    }

                    ImGui::TreePop();
                }

                if (c.data && ImGui::TreeNodeEx("Foliage Palette", ImGuiTreeNodeFlags_None))
                {
                    if (UI::Button("Add Foliage Type", UI::ButtonVariant::Outline, UI::ButtonSize::Small, ImVec2(145.0f, 22.0f), ICON_LC_PLUS))
                    {
                        FoliageType ft;
                        ft.name = "Foliage " + std::to_string(c.data->foliageTypes.size());
                        c.data->foliageTypes.push_back(ft);
                        c.data->dirty = true;
                    }

                    int removeFtIdx = -1;
                    for (size_t fi = 0; fi < c.data->foliageTypes.size(); ++fi)
                    {
                        auto &ft = c.data->foliageTypes[fi];
                        ImGui::PushID(static_cast<int>(fi));
                        const std::string header = "[" + std::to_string(fi) + "] " + ft.name;
                        if (ImGui::TreeNode(header.c_str()))
                        {
                            static const char *scatterModes[] = { "Procedural Dense", "Sparse Painted" };
                            int smIdx = static_cast<int>(ft.scatterMode);
                            if (UI::DrawComboBox("Scatter Mode", scatterModes, IM_ARRAYSIZE(scatterModes), &smIdx))
                            {
                                ft.scatterMode = static_cast<FoliageScatterMode>(smIdx);
                                c.data->dirty = true;
                            }

                            UI::DrawFloatControl("Density (/m^2)", &ft.densityPerSqMeter, 0.25f, 0.05f, 64.0f);
                            UI::DrawFloatControl("Min Scale", &ft.minScale, 0.05f, 0.1f, 10.0f);
                            UI::DrawFloatControl("Max Scale", &ft.maxScale, 0.05f, 0.1f, 10.0f);
                            UI::DrawFloatControl("Max Draw Distance", &ft.maxDrawDistance, 5.0f, 10.0f, 1000.0f);
                            UI::DrawFloatControl("Min Slope (deg)", &ft.minSlopeDeg, 1.0f, 0.0f, 90.0f);
                            UI::DrawFloatControl("Max Slope (deg)", &ft.maxSlopeDeg, 1.0f, 0.0f, 90.0f);
                            UI::DrawFloatControl("Cluster Threshold", &ft.clusterThreshold, 0.02f, 0.0f, 1.0f);
                            UI::DrawFloatControl("Wind Strength", &ft.windStrength, 0.02f, 0.0f, 3.0f);
                            UI::DrawFloatControl("Wind Speed", &ft.windSpeed, 0.1f, 0.0f, 10.0f);
                            UI::DrawColorVec4("Subsurface Tint", ft.subsurfaceTint);
                            UI::DrawFloatControl("Terrain Color Blend", &ft.terrainColorBlend, 0.02f, 0.0f, 1.0f);
                            UI::DrawSwitch("Cast Shadows", &ft.castShadows);

                            if (UI::Button("Remove Foliage", UI::ButtonVariant::Outline, UI::ButtonSize::Small, ImVec2(-1.0f, 22.0f), ICON_LC_TRASH_2))
                            {
                                removeFtIdx = static_cast<int>(fi);
                            }
                            ImGui::TreePop();
                        }
                        ImGui::PopID();
                    }

                    if (removeFtIdx >= 0 && removeFtIdx < static_cast<int>(c.data->foliageTypes.size()))
                    {
                        c.data->foliageTypes.erase(c.data->foliageTypes.begin() + removeFtIdx);
                        c.data->dirty = true;
                    }

                    ImGui::TreePop();
                }

                if (ImGui::TreeNodeEx("Terrain Tools", ImGuiTreeNodeFlags_DefaultOpen))
                {
                    const int curTool = static_cast<int>(ctx.scenePanel->GetTerrainEditor().toolMode);
                    static const char *toolLabels[] = { "Off", "Sculpt", "Paint", "Foliage", "Hole" };
                    int nextTool = curTool;
                    if (UI::DrawComboBox("Tool Mode", toolLabels, IM_ARRAYSIZE(toolLabels), &nextTool))
                    {
                        const TerrainToolMode newMode = static_cast<TerrainToolMode>(nextTool);
                        ctx.scenePanel->GetTerrainEditor().SetToolMode(newMode);
                        if (newMode != TerrainToolMode::None)
                        {
                            if (ctx.scenePanel) ctx.scenePanel->SetViewportMode(EditorViewportMode::Landscape);
                        }
                        else
                        {
                            if (ctx.scenePanel) ctx.scenePanel->SetViewportMode(EditorViewportMode::Selection);
                        }
                    }

                    if (ctx.scenePanel->GetTerrainEditor().IsActive())
                    {
                        if (ctx.scenePanel->GetTerrainEditor().toolMode == TerrainToolMode::Sculpt)
                        {
                            static const char *sculptModes[] = { "Raise", "Lower", "Flatten", "Smooth", "Noise" };
                            int modeIdx = 0;
                            switch (ctx.scenePanel->GetTerrainEditor().brush.mode)
                            {
                                case BrushMode::Raise: modeIdx = 0; break;
                                case BrushMode::Lower: modeIdx = 1; break;
                                case BrushMode::Flatten: modeIdx = 2; break;
                                case BrushMode::Smooth: modeIdx = 3; break;
                                case BrushMode::Noise: modeIdx = 4; break;
                                default: modeIdx = 0; break;
                            }
                            if (UI::DrawComboBox("Sculpt Mode", sculptModes, IM_ARRAYSIZE(sculptModes), &modeIdx))
                            {
                                static const BrushMode map[] = { BrushMode::Raise, BrushMode::Lower, BrushMode::Flatten, BrushMode::Smooth, BrushMode::Noise };
                                ctx.scenePanel->GetTerrainEditor().brush.mode = map[modeIdx];
                            }
                        }
                        else
                        {
                            static const char *paintModes[] = { "Paint", "Erase" };
                            int pIdx = (ctx.scenePanel->GetTerrainEditor().brush.mode == BrushMode::Erase) ? 1 : 0;
                            if (UI::DrawComboBox("Brush Action", paintModes, IM_ARRAYSIZE(paintModes), &pIdx))
                            {
                                ctx.scenePanel->GetTerrainEditor().brush.mode = (pIdx == 1) ? BrushMode::Erase : BrushMode::Paint;
                            }
                        }

                        static const char *shapeLabels[] = { "Circle", "Square", "CustomAlpha", "Noise" };
                        int shapeIdx = static_cast<int>(ctx.scenePanel->GetTerrainEditor().brush.shape);
                        if (UI::DrawComboBox("Brush Shape", shapeLabels, IM_ARRAYSIZE(shapeLabels), &shapeIdx))
                        {
                            ctx.scenePanel->GetTerrainEditor().brush.shape = static_cast<BrushShape>(shapeIdx);
                        }

                        UI::DrawFloatControl("Brush Radius", &ctx.scenePanel->GetTerrainEditor().brush.radius, 0.5f, 0.5f, 500.0f);
                        UI::DrawFloatControl("Brush Strength", &ctx.scenePanel->GetTerrainEditor().brush.strength, 0.1f, 0.05f, 100.0f);
                        UI::DrawFloatControl("Brush Falloff", &ctx.scenePanel->GetTerrainEditor().brush.fallOff, 0.02f, 0.0f, 1.0f);

                        if (ctx.scenePanel->GetTerrainEditor().toolMode == TerrainToolMode::Paint && c.data)
                        {
                            int layerIdx = static_cast<int>(ctx.scenePanel->GetTerrainEditor().activePaintLayer);
                            const int maxLayers = std::max(1, static_cast<int>(c.data->layers.size()));
                            if (UI::DrawIntControl("Paint Layer", &layerIdx, 1, 0, maxLayers - 1))
                            {
                                ctx.scenePanel->GetTerrainEditor().activePaintLayer = static_cast<uint32_t>(std::clamp(layerIdx, 0, static_cast<int>(kMaxTerrainLayers) - 1));
                            }
                        }
                        else if (ctx.scenePanel->GetTerrainEditor().toolMode == TerrainToolMode::Foliage)
                        {
                            UI::DrawSwitch("Paint Sparse Trees/Rocks", &ctx.scenePanel->GetTerrainEditor().paintSparseFoliage);
                            if (ctx.scenePanel->GetTerrainEditor().paintSparseFoliage && c.data && !c.data->foliageTypes.empty())
                            {
                                int fIdx = static_cast<int>(ctx.scenePanel->GetTerrainEditor().activeFoliageType);
                                if (UI::DrawIntControl("Foliage Type", &fIdx, 1, 0, static_cast<int>(c.data->foliageTypes.size()) - 1))
                                {
                                    ctx.scenePanel->GetTerrainEditor().activeFoliageType = static_cast<uint32_t>(fIdx);
                                }
                            }
                        }

                        ImGui::TextDisabled("LMB: Apply | Shift+LMB: Invert | [ / ]: Radius | Esc: Exit");
                    }

                    if (c.data)
                    {
                        const std::string saveLabel = c.data->dirty ? "Save Terrain (.ter)*" : "Save Terrain (.ter)";
                        if (UI::Button(saveLabel.c_str(), UI::ButtonVariant::Secondary, UI::ButtonSize::Small, ImVec2(-1.0f, 22.0f), ICON_LC_SAVE))
                        {
                            Project *proj = m_Scene ? m_Scene->GetProject() : nullptr;
                            Ref<Project> activeProj = Project::GetActive();
                            if (!proj) proj = activeProj.get();

                            if (c.heightmapHandle != AssetHandle(0))
                            {
                                const AssetMetaData meta = assetManager->GetMetaData(c.heightmapHandle);
                                if (!meta.filepath.empty())
                                {
                                    const std::filesystem::path savePath = proj ? proj->GetProjectFilepath(meta.filepath) : meta.filepath;
                                    c.data->Serialize(savePath);
                                    LOG_INFO("[Terrain] Saved terrain asset to {}", savePath.generic_string());
                                }
                            }
                            else if (proj)
                            {
                                std::string entityName = selectedEntity.HasComponent<IDComponent>()
                                    ? selectedEntity.GetComponent<IDComponent>().name
                                    : std::string("Terrain");
                                if (entityName.empty()) entityName = "Terrain";
                                std::filesystem::path savePath = proj->GetAssetDirectory() / (entityName + ".ter");
                                if (c.data->Serialize(savePath))
                                {
                                    AssetHandle imported = assetManager->ImportAsset(savePath);
                                    if (imported != AssetHandle(0))
                                    {
                                        c.heightmapHandle = imported;
                                        c.dirty = true;
                                    }
                                    LOG_INFO("[Terrain] Created & saved terrain asset to {}", savePath.generic_string());
                                }
                            }
                        }
                    }

                    ImGui::TreePop();
                }

                if (rebuildGPU)
                {
                    c.gpuInitialized = false;
                    TerrainComponent compBeforeCmd = compBefore;
                    TerrainComponent compAfterCmd = c;
                    compBeforeCmd.ReleaseGPU();
                    compAfterCmd.ReleaseGPU();
                    CommandManager::AddCommand(CreateScope<ComponentPropertyCommand<TerrainComponent>>(m_Scene, selectedEntity.GetUUID(), compBeforeCmd, compAfterCmd));
                }
            });
        });

        registry.Register(CompType_ParticleSystem, "ParticleSystem", 370, [](InspectorContext &ctx)
        {
            Scene *m_Scene = ctx.scene;
            EditorLayer *m_EditorLayer = ctx.editorLayer;
            Entity selectedEntity = ctx.entity;
            AssetManager *assetManager = ctx.assetManager;
            Project *project = m_EditorLayer ? m_EditorLayer->GetActiveProject().get() : nullptr;
            (void)m_Scene; (void)m_EditorLayer; (void)selectedEntity; (void)assetManager; (void)project;

            ctx.RenderComponent<ParticleSystemComponent>("Particle System", [ & ]()
            {
                auto &c = selectedEntity.GetComponent<ParticleSystemComponent>();

                // Playback & Controls
                UI::DrawSwitch("Playing", &c.isPlaying);
                if (UI::Button("Reset", UI::ButtonVariant::Outline, UI::ButtonSize::Small, ImVec2(0.0f, 22.0f), ICON_LC_ROTATE_CCW))
                {
                    c.system = nullptr;
                }

                ImGui::SameLine(0.0f, 6.0f);
                if (UI::Button("Smoke", UI::ButtonVariant::Outline, UI::ButtonSize::Small, ImVec2(0.0f, 22.0f), ICON_LC_WIND))
                {
                    c.settings = ParticleEmitterSettings::CreateSmoke();
                    c.system = nullptr;
                }
                ImGui::SameLine(0.0f, 4.0f);
                if (UI::Button("Fire", UI::ButtonVariant::Outline, UI::ButtonSize::Small, ImVec2(0.0f, 22.0f), ICON_LC_FLAME))
                {
                    c.settings = ParticleEmitterSettings::CreateFire();
                    c.system = nullptr;
                }
                ImGui::SameLine(0.0f, 4.0f);
                if (UI::Button("Spark", UI::ButtonVariant::Outline, UI::ButtonSize::Small, ImVec2(0.0f, 22.0f), ICON_LC_ZAP))
                {
                    c.settings = ParticleEmitterSettings::CreateSpark();
                    c.system = nullptr;
                }

                ImGui::Spacing();
                ImGui::SeparatorText("Emitter");

                int typeIdx = static_cast<int>(c.settings.type);
                static const char *emitterTypeLabels[] = { "Smoke", "Fire", "Spark", "Custom" };
                if (UI::DrawComboBox("Emitter Type", emitterTypeLabels, IM_ARRAYSIZE(emitterTypeLabels), &typeIdx))
                {
                    c.settings.type = static_cast<ParticleEmitterType>(typeIdx);
                }

                int blendIdx = static_cast<int>(c.settings.blendMode);
                static const char *blendModeLabels[] = { "Alpha", "Additive" };
                if (UI::DrawComboBox("Blend Mode", blendModeLabels, IM_ARRAYSIZE(blendModeLabels), &blendIdx))
                {
                    c.settings.blendMode = static_cast<ParticleBlendMode>(blendIdx);
                }

                int maxP = static_cast<int>(c.settings.maxParticles);
                if (UI::DrawIntControl("Max Particles", &maxP, 100, 10, 200000))
                {
                    c.settings.maxParticles = static_cast<uint32_t>(std::max(10, maxP));
                    c.system = nullptr;
                }

                UI::DrawFloatControl("Emission Rate", &c.settings.emissionRate, 1.0f, 0.0f, 10000.0f);
                UI::DrawFloatControl("Spawn Radius", &c.settings.spawnRadius, 0.01f, 0.0f, 50.0f);

                ImGui::Spacing();
                ImGui::SeparatorText("Lifetime");
                UI::DrawFloatControl("Lifetime Min", &c.settings.lifetimeMin, 0.05f, 0.01f, 60.0f);
                UI::DrawFloatControl("Lifetime Max", &c.settings.lifetimeMax, 0.05f, 0.01f, 60.0f);
                if (c.settings.lifetimeMax < c.settings.lifetimeMin)
                {
                    c.settings.lifetimeMax = c.settings.lifetimeMin;
                }

                ImGui::Spacing();
                ImGui::SeparatorText("Physics & Motion");
                UI::DrawVec3Control("Velocity Min", c.settings.velocityMin, 0.05f);
                UI::DrawVec3Control("Velocity Max", c.settings.velocityMax, 0.05f);
                UI::DrawVec3Control("Acceleration", c.settings.acceleration, 0.05f);
                UI::DrawFloatControl("Drag", &c.settings.drag, 0.01f, 0.0f, 10.0f);
                UI::DrawFloatControl("Velocity Align", &c.settings.velocityAlignment, 0.02f, 0.0f, 1.0f);

                ImGui::Spacing();
                ImGui::SeparatorText("Size & Rotation");
                UI::DrawVec2Control("Start Size", c.settings.startSize, 0.02f);
                UI::DrawVec2Control("End Size", c.settings.endSize, 0.02f);
                UI::DrawFloatControl("Rot Speed Min", &c.settings.rotationSpeedMin, 0.05f, -30.0f, 30.0f);
                UI::DrawFloatControl("Rot Speed Max", &c.settings.rotationSpeedMax, 0.05f, -30.0f, 30.0f);

                ImGui::Spacing();
                ImGui::SeparatorText("Color");
                UI::DrawColorVec4("Start Color", c.settings.startColor);
                UI::DrawColorVec4("End Color", c.settings.endColor);

                ImGui::Spacing();
                ImGui::SeparatorText("Texture (Optional)");
                const bool isTextureLoaded = c.settings.textureHandle != AssetHandle(0);
                const std::string textureLabel = isTextureLoaded ? assetManager->GetAssetDisplayName(c.settings.textureHandle) : "Drag Texture Here";
                UI::DrawButtonWithColumn("Texture", textureLabel.c_str(), nullptr, [ & ]()
                {
                    if (ImGui::BeginDragDropTarget())
                    {
                        if (const ImGuiPayload *payload = ImGui::AcceptDragDropPayload(DND_PAYLOAD_CONTENT_BROWSER_ITEM))
                        {
                            LOG_ASSERT(payload->DataSize == sizeof(AssetHandle), "WRONG ITEM, that should be an asset handle");
                            AssetHandle handle = *static_cast<const AssetHandle *>(payload->Data);
                            AssetType type = assetManager->GetAssetType(handle);
                            if (type == AssetType::Texture)
                            {
                                c.settings.textureHandle = handle;
                            }
                        }
                        ImGui::EndDragDropTarget();
                    }

                    if (isTextureLoaded)
                    {
                        ctx.DrawRevealAssetButton(c.settings.textureHandle, "##RevealParticleTex");
                        ImGui::SameLine(0.0f, 4.0f);
                        if (UI::IconButton("##ClearParticleTex", ICON_LC_X, UI::ButtonVariant::Outline, UI::ButtonSize::IconSm, "Clear Texture"))
                        {
                            c.settings.textureHandle = AssetHandle(0);
                        }
                    }
                });
            });
        });

        registry.Register(CompType_NavMesh, "NavMesh", 380, [](InspectorContext &ctx)
        {
            Scene *m_Scene = ctx.scene;
            Entity selectedEntity = ctx.entity;
            ctx.RenderComponent<NavMeshComponent>("NavMesh", [&]()
            {
                auto &c = selectedEntity.GetComponent<NavMeshComponent>();
                UI::DrawFloatControl("Cell Size", &c.settings.cellSize, 0.05f, 0.1f, 4.0f);
                UI::DrawFloatControl("Agent Radius", &c.settings.agentRadius, 0.05f, 0.1f, 5.0f);
                UI::DrawFloatControl("Agent Height", &c.settings.agentHeight, 0.05f, 0.2f, 10.0f);
                UI::DrawFloatControl("Max Slope (deg)", &c.settings.maxSlopeDegrees, 1.0f, 5.0f, 85.0f);
                UI::DrawFloatControl("Max Step Height", &c.settings.maxStepHeight, 0.05f, 0.05f, 4.0f);
                UI::DrawVec3Control("Bounds Min", c.settings.boundsMin, 0.5f);
                UI::DrawVec3Control("Bounds Max", c.settings.boundsMax, 0.5f);
                UI::DrawSwitch("Auto Bake On Start", &c.autoBakeOnStart);
                UI::DrawSwitch("Draw Debug Overlay", &c.drawDebug);

                if (UI::Button("Bake NavMesh", UI::ButtonVariant::Primary, UI::ButtonSize::Small, ImVec2(-1.0f, 24.0f), ICON_LC_MAP))
                {
                    if (m_Scene)
                        m_Scene->BakeNavMesh(selectedEntity);
                }
                if (UI::Button("Clear NavMesh", UI::ButtonVariant::Outline, UI::ButtonSize::Small, ImVec2(-1.0f, 22.0f), ICON_LC_TRASH_2))
                {
                    if (c.navMesh)
                        c.navMesh->Clear();
                }

                const bool isBuilt = c.navMesh && c.navMesh->IsBuilt();
                const int32_t gw = c.navMesh ? c.navMesh->GetGridWidth() : 0;
                const int32_t gh = c.navMesh ? c.navMesh->GetGridHeight() : 0;
                const size_t nodeCount = c.navMesh ? c.navMesh->GetNodeCount() : 0;
                const size_t edgeCount = c.navMesh ? c.navMesh->GetEdgeCount() : 0;
                ImGui::Text("Status: %s | Grid: %dx%d", isBuilt ? "Baked" : "Not Baked", gw, gh);
                ImGui::Text("Walkable Nodes: %zu | Edges: %zu", nodeCount, edgeCount);
            });
        });

        registry.Register(CompType_NavAgent, "NavAgent", 385, [](InspectorContext &ctx)
        {
            Entity selectedEntity = ctx.entity;
            ctx.RenderComponent<NavAgentComponent>("Nav Agent", [&]()
            {
                auto &c = selectedEntity.GetComponent<NavAgentComponent>();
                UI::DrawFloatControl("Radius", &c.radius, 0.05f, 0.1f, 5.0f);
                UI::DrawFloatControl("Height", &c.height, 0.05f, 0.2f, 10.0f);
                UI::DrawFloatControl("Max Speed", &c.maxSpeed, 0.1f, 0.1f, 50.0f);
                UI::DrawFloatControl("Acceleration", &c.acceleration, 0.25f, 0.5f, 100.0f);
                UI::DrawFloatControl("Stopping Distance", &c.stoppingDistance, 0.05f, 0.05f, 10.0f);
                UI::DrawFloatControl("Avoidance Weight", &c.avoidanceWeight, 0.05f, 0.0f, 3.0f);
                UI::DrawSwitch("Auto Rotate", &c.autoRotate);
                UI::DrawFloatControl("Angular Speed (deg/s)", &c.angularSpeed, 5.0f, 30.0f, 1080.0f);
                UI::DrawSwitch("Use Root Motion", &c.useRootMotion);
                UI::DrawSwitch("Draw Debug Path", &c.drawDebug);
                UI::DrawSwitch("Has Target", &c.hasTarget);
                UI::DrawVec3Control("Target Position", c.targetPosition, 0.1f);
                const float desiredSpd = glm::length(glm::vec2(c.desiredVelocity.x, c.desiredVelocity.z));
                const float actualSpd = glm::length(glm::vec2(c.runtimeVelocity.x, c.runtimeVelocity.z));
                ImGui::Text("Desired: %.2f m/s | Actual: %.2f m/s | Rem: %.2fm", desiredSpd, actualSpd, c.remainingDistance);
                ImGui::Text("Waypoints: %zu | Cursor: %zu", c.currentPath.size(), c.pathCursor);
            });
        });

        registry.Register(CompType_BehaviorTree, "BehaviorTree", 390, [](InspectorContext &ctx)
        {
            Entity selectedEntity = ctx.entity;
            ctx.RenderComponent<BehaviorTreeComponent>("Behavior Tree", [&]()
            {
                auto &c = selectedEntity.GetComponent<BehaviorTreeComponent>();
                UI::DrawSwitch("Enabled", &c.enabled);
                UI::DrawFloatControl("Tick Interval (s)", &c.tickInterval, 0.01f, 0.0f, 10.0f);
                char nameBuf[128] = {};
                std::strncpy(nameBuf, c.treeName.c_str(), sizeof(nameBuf) - 1);
                if (UI::TextField("Tree Name", nameBuf, sizeof(nameBuf)))
                {
                    c.treeName = nameBuf;
                }
                if (c.runner)
                {
                    static const char *statusNames[] = { "Success", "Failure", "Running" };
                    ImGui::Text("Last Status: %s | Blackboard Keys: %zu",
                        statusNames[static_cast<int>(c.runner->GetLastStatus())],
                        c.runner->GetBlackboard().GetAll().size());
                }
            });
        });

    }
}
