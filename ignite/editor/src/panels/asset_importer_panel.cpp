// Copyright (c) 2026 Evangelion Manuhutu

#include "pch.hpp"
#include "asset_importer_panel.hpp"

#include "ignite/project/project.hpp"
#include "ignite/asset/asset_worker.hpp"
#include "ignite/asset/asset_importer.hpp"
#include "ignite/graphics/objects/mesh.hpp"
#include "ignite/graphics/font.hpp"
#include "ignite/core/profiler/profiler.hpp"
#include "ignite/serializer/binary_serializer.hpp"
#include "ignite/serializer/serializer.hpp"

#include "editor_layer.hpp"

#include <algorithm>
#include <cctype>
#include <condition_variable>
#include <format>
#include <mutex>
#include <filesystem>

namespace ignite
{
    namespace
    {
        bool IsMeshImportDialogFile(const std::filesystem::path &filepath)
        {
            return GetAssetTypeFromExtension(stringutils::ToLower(filepath.extension().string())) == AssetType::Mesh;
        }

        bool IsTextureImportDialogFile(const std::filesystem::path &filepath)
        {
            return GetAssetTypeFromExtension(stringutils::ToLower(filepath.extension().string())) == AssetType::Texture;
        }

        bool IsFontImportDialogFile(const std::filesystem::path &filepath)
        {
            return GetAssetTypeFromExtension(stringutils::ToLower(filepath.extension().string())) == AssetType::Font;
        }

        bool IsPathWithin(const std::filesystem::path &path, const std::filesystem::path &base)
        {
            auto baseIt = base.begin();
            auto pathIt = path.begin();

            for (; baseIt != base.end(); ++baseIt, ++pathIt)
            {
                if (pathIt == path.end() || *baseIt != *pathIt)
                {
                    return false;
                }
            }

            return true;
        }
    }

    AssetImporterPanel::AssetImporterPanel(const char *name, EditorLayer *editor)
        : IPanel(name, editor)
    {
        m_ImportSignalToken = SignalBus::Subscribe<AssetImportSignal>([this](const AssetImportSignal& signal)
        {
            OnAssetImportSignal(signal);
        });
    }

    AssetImporterPanel::~AssetImporterPanel()
    {
        if (m_EditorLayer)
        {
            m_EditorLayer->m_AssetImporterPanel = nullptr;
        }
        SignalBus::Unsubscribe<AssetImportSignal>(m_ImportSignalToken);
        m_ImportSignalToken = kInvalidSignalToken;
    }

    bool AssetImporterPanel::OnAssetImportSignal(const AssetImportSignal &signal)
    {
        IGN_PROFILE_FUNCTION();
        ResetImportState();

        m_TargetDirectory = signal.targetDirectory;
        if (m_TargetDirectory.empty())
        {
            m_TargetDirectory = m_EditorLayer->GetActiveProject()->GetAssetDirectory();
        }

        for (auto &payload : signal.payloads)
        {
			if (payload.metadata.type == AssetType::Invalid)
			{
				LOG_WARN("[Asset Importer] Skipped invalid asset type for file: {0}", payload.metadata.filepath.generic_string());
				continue;
			}

			if (!m_ImportQueues.contains(payload.metadata.type))
			{
				m_ImportTypeOrder.push_back(payload.metadata.type);
			}

			m_ImportQueues[payload.metadata.type].push(payload);
        }

        m_TotalImportItems = 0;
        for (const auto &[type, queue] : m_ImportQueues)
        {
            m_TotalImportItems += (int)queue.size();
        }
        m_ImportedItems = 0;

        if (!AdvanceToNextAsset())
        {
            return false;
        }

        m_ShowImporterWindow = true;
        return true;
    }

    void AssetImporterPanel::OnUpdate(float deltaTime)
    {
        IGN_PROFILE_FUNCTION();
        (void)deltaTime;

        // Poll importer
        if (m_IsImporting)
        {
            if (m_TotalImportItems > 0)
            {
                float progress = (float)m_ImportedItems / (float)m_TotalImportItems;
                m_EditorLayer->SetLoadingProgress(progress);
            }

            if (m_ActiveImportJobs <= 0)
            {
                m_EditorLayer->SaveProject();
                m_EditorLayer->RefreshContentBrowsers();

                if (auto project = m_EditorLayer->GetActiveProject())
                {
                    if (auto assetManager = AssetManager::GetInstance())
                    {
                        assetManager->ResumeUnloadAssets();
                    }
                }

                if (AdvanceToNextAsset())
                {
                    m_ShowImporterWindow = true;
                }
                else
                {
                    ResetImportState();
                    m_EditorLayer->SetStatusText("Ready");
                    m_EditorLayer->SetLoadingProgress(0.0f);
                }

                m_IsImporting = false;
            }
        }
    }

    void AssetImporterPanel::OnGuiRender()
    {
        IGN_PROFILE_FUNCTION();

        if (m_ShowImporterWindow)
        {
			if (ImGui::Begin("Asset Importer", &m_ShowImporterWindow, ImGuiWindowFlags_AlwaysAutoResize))
			{
				if (!m_CurrentAsset.has_value())
				{
					ImGui::TextDisabled("No pending assets.");
					if (ImGui::Button("Close"))
					{
						ResetImportState();
					}
					ImGui::End();
					return;
				}

				const auto &currentImportData = m_CurrentAsset.value();
				ImGui::Text("File: %s", currentImportData.metadata.filepath.generic_string().c_str());
				ImGui::Text("Type: %s", AssetTypeToString(currentImportData.metadata.type).c_str());
				ImGui::Separator();

				switch (currentImportData.metadata.type)
				{
				case AssetType::Mesh:
				case AssetType::StaticMesh:
				case AssetType::SkeletalMesh:
					DrawMeshImportOptions(m_CurrentAsset.value());
					break;
				case AssetType::Texture:
					DrawTextureImportOptions(m_CurrentAsset.value());
					break;
				case AssetType::Font:
					DrawFontImportOptions(m_CurrentAsset.value());
					break;
				default:
					DrawGenericImportOptions(m_CurrentAsset.value());
					break;
				}

				ImGui::Separator();
				ImGui::Checkbox("Skip dialog for same asset type as this file", &m_SkipDialogForSameType);
				ImGui::Separator();

				if (ImGui::Button("Import##import_button"))
				{
					ImportCurrentAsset();
				}

				ImGui::SameLine();
				if (ImGui::Button("Skip"))
				{
					SkipCurrentAsset();
				}

				ImGui::SameLine();
				if (ImGui::Button("Cancel"))
				{
					ResetImportState();
				}
			}
			ImGui::End();
        }
    }

    void AssetImporterPanel::EnsureMeshInspectionLoaded(const std::filesystem::path &filepath)
    {
        if (filepath.empty() || filepath == m_CachedInspectionPath)
            return;

        m_CachedInspectionPath = filepath;
        m_CachedMeshInspection = MeshLoader::InspectFile(filepath.generic_string(), AssetManager::GetInstance());
        m_SelectedAnimationFlags.assign(m_CachedMeshInspection.animations.size(), true);
        if (m_CachedMeshInspection.valid && m_CachedMeshInspection.isSkinned)
        {
            m_MeshImportType = AssetType::SkeletalMesh;
            m_PendingTabSelect = true;
        }
        else if (m_CachedMeshInspection.valid)
        {
            m_MeshImportType = AssetType::StaticMesh;
            m_PendingTabSelect = true;
        }
    }

    void AssetImporterPanel::DrawMeshImportOptions(const FileImportPayload &payload)
    {
        IGN_PROFILE_FUNCTION();
        EnsureMeshInspectionLoaded(payload.metadata.filepath);

        if (m_CachedMeshInspection.valid)
        {
            if (ImGui::TreeNodeEx("Source Asset Summary", ImGuiTreeNodeFlags_DefaultOpen))
            {
                ImGui::Text("Format: %s | Nodes: %d | Meshes: %d | Submeshes: %d",
                    m_CachedMeshInspection.sourceFormat.c_str(),
                    m_CachedMeshInspection.nodeCount,
                    m_CachedMeshInspection.meshCount,
                    m_CachedMeshInspection.submeshCount);
                ImGui::Text("Materials: %d | Textures: %d | Skeleton: %s (%d bones)",
                    m_CachedMeshInspection.materialCount,
                    m_CachedMeshInspection.textureCount,
                    m_CachedMeshInspection.hasSkeleton ? "Yes" : "No",
                    m_CachedMeshInspection.boneCount);
                ImGui::Text("Animations Found: %d", static_cast<int>(m_CachedMeshInspection.animations.size()));

                if (!m_CachedMeshInspection.submeshNames.empty() && ImGui::TreeNode("Submeshes & Hierarchy"))
                {
                    for (size_t i = 0; i < m_CachedMeshInspection.submeshNames.size(); ++i)
                    {
                        ImGui::BulletText("%s", m_CachedMeshInspection.submeshNames[i].c_str());
                    }
                    ImGui::TreePop();
                }

                if (!m_CachedMeshInspection.animations.empty() && ImGui::TreeNode("Discovered Animation Clips"))
                {
                    for (size_t i = 0; i < m_CachedMeshInspection.animations.size(); ++i)
                    {
                        const auto &clip = m_CachedMeshInspection.animations[i];
                        ImGui::BulletText("%s (%.2fs @ %.0f Hz)", clip.name.c_str(), clip.durationSeconds, clip.sampleRate);
                    }
                    ImGui::TreePop();
                }
                ImGui::TreePop();
            }
            ImGui::Separator();
        }
        else if (!m_CachedMeshInspection.errorMessage.empty())
        {
            ImGui::TextDisabled("Inspection failed: %s", m_CachedMeshInspection.errorMessage.c_str());
            ImGui::Separator();
        }

        auto drawCommonTransformAndGeometryOptions = [](MeshImportOptions &opts, bool isSkeletalTab)
        {
            if (ImGui::TreeNode("Transform & Geometry Options"))
            {
                ImGui::DragFloat("Import Scale", &opts.importScale, 0.01f, 0.001f, 1000.0f);
                ImGui::DragFloat3("Import Translation", &opts.importTranslation.x, 0.05f);
                ImGui::DragFloat3("Import Rotation (deg)", &opts.importRotationDegrees.x, 0.5f);
                ImGui::Checkbox("Convert Scene Units (to meters)", &opts.convertSceneUnits);
                if (!isSkeletalTab)
                {
                    ImGui::Checkbox("Bake Node Transforms", &opts.bakeNodeTransforms);
                }
                ImGui::Checkbox("Flip UVs", &opts.flipUVs);
                ImGui::Checkbox("Import Vertex Colors", &opts.importVertexColors);
                ImGui::Checkbox("Compute Normals If Missing", &opts.computeNormalsIfMissing);
                ImGui::Checkbox("Compute Tangents", &opts.computeTangents);
                ImGui::Separator();
                ImGui::Checkbox("Optimize Mesh (meshoptimizer)", &opts.optimizeMesh);
                ImGui::Checkbox("Generate LODs", &opts.generateLODs);
                if (opts.generateLODs)
                {
                    int lodCount = static_cast<int>(opts.lodCount);
                    if (ImGui::SliderInt("LOD Count", &lodCount, 1, 8))
                    {
                        opts.lodCount = static_cast<uint32_t>(std::clamp(lodCount, 1, 8));
                    }
                }
                ImGui::TreePop();
            }
        };

        if (ImGui::BeginTabBar("##mesh_importer_tab_bar"))
        {
			const ImGuiTabItemFlags staticFlags = (m_PendingTabSelect && m_MeshImportType == AssetType::StaticMesh) ? ImGuiTabItemFlags_SetSelected : ImGuiTabItemFlags_None;
			if (ImGui::BeginTabItem("Static Mesh", nullptr, staticFlags))
			{
				m_MeshImportType = AssetType::StaticMesh;

				ImGui::Checkbox("Combine Meshes", &m_StaticMeshImportPayload.combineMeshes);
				if (m_StaticMeshImportPayload.combineMeshes)
				{
					m_StaticMeshImportPayload.generatePrefab = false;
					ImGui::BeginDisabled();
				}
				ImGui::Checkbox("Generate Prefab & Node Parts", &m_StaticMeshImportPayload.generatePrefab);
				if (m_StaticMeshImportPayload.combineMeshes)
				{
					ImGui::EndDisabled();
				}

				ImGui::Checkbox("Import Materials", &m_StaticMeshImportPayload.importMaterials);
				if (!m_StaticMeshImportPayload.importMaterials)
				{
					ImGui::BeginDisabled();
				}
				ImGui::Checkbox("Import Textures", &m_StaticMeshImportPayload.importTextures);
				if (!m_StaticMeshImportPayload.importMaterials)
				{
					ImGui::EndDisabled();
				}
				ImGui::Checkbox("Force Rebuild", &m_StaticMeshImportPayload.forceRebuild);

				drawCommonTransformAndGeometryOptions(m_StaticMeshImportPayload.meshOptions, false);
				ImGui::EndTabItem();
			}

			const ImGuiTabItemFlags skelFlags = (m_PendingTabSelect && m_MeshImportType == AssetType::SkeletalMesh) ? ImGuiTabItemFlags_SetSelected : ImGuiTabItemFlags_None;
			if (ImGui::BeginTabItem("Skeletal Mesh", nullptr, skelFlags))
			{
				m_MeshImportType = AssetType::SkeletalMesh;

				ImGui::Checkbox("Import Mesh", &m_SkeletalMeshImportPayload.importMesh);
				ImGui::Checkbox("Combine Meshes", &m_SkeletalMeshImportPayload.combineMeshes);
				if (m_SkeletalMeshImportPayload.combineMeshes)
				{
					m_SkeletalMeshImportPayload.generatePrefab = false;
					ImGui::BeginDisabled();
				}
				ImGui::Checkbox("Generate Prefab & Part Assets", &m_SkeletalMeshImportPayload.generatePrefab);
				if (m_SkeletalMeshImportPayload.combineMeshes)
				{
					ImGui::EndDisabled();
				}

				ImGui::Checkbox("Import Materials", &m_SkeletalMeshImportPayload.importMaterials);
				if (!m_SkeletalMeshImportPayload.importMaterials)
				{
					ImGui::BeginDisabled();
				}
				ImGui::Checkbox("Import Textures", &m_SkeletalMeshImportPayload.importTextures);
				if (!m_SkeletalMeshImportPayload.importMaterials)
				{
					ImGui::EndDisabled();
				}
				ImGui::Checkbox("Import Skeleton", &m_SkeletalMeshImportPayload.importSkeleton);
				ImGui::Checkbox("Import Animations", &m_SkeletalMeshImportPayload.importAnimations);
				ImGui::Checkbox("Force Rebuild", &m_SkeletalMeshImportPayload.forceRebuild);

				drawCommonTransformAndGeometryOptions(m_SkeletalMeshImportPayload.meshOptions, true);

				if (m_SkeletalMeshImportPayload.importAnimations)
				{
					if (ImGui::TreeNodeEx("Animation Options", ImGuiTreeNodeFlags_DefaultOpen))
					{
						ImGui::DragFloat("Animation Sample Rate (Hz)", &m_SkeletalMeshImportPayload.meshOptions.animationSampleRate, 1.0f, 1.0f, 240.0f, "%.0f");
						ImGui::Checkbox("Import All Animations", &m_SkeletalMeshImportPayload.meshOptions.importAllAnimations);

						if (!m_SkeletalMeshImportPayload.meshOptions.importAllAnimations && !m_CachedMeshInspection.animations.empty())
						{
							if (ImGui::TreeNodeEx("Select Animation Clips", ImGuiTreeNodeFlags_DefaultOpen))
							{
								for (size_t i = 0; i < m_CachedMeshInspection.animations.size(); ++i)
								{
									bool checked = i < m_SelectedAnimationFlags.size() ? m_SelectedAnimationFlags[i] : true;
									const auto &clip = m_CachedMeshInspection.animations[i];
									if (ImGui::Checkbox(std::format("{} ({:.2f}s)##anim_clip_{}", clip.name, clip.durationSeconds, i).c_str(), &checked))
									{
										if (i < m_SelectedAnimationFlags.size())
											m_SelectedAnimationFlags[i] = checked;
									}
								}
								ImGui::TreePop();
							}
						}

						ImGui::Checkbox("Use Existing Skeleton", &m_SkeletalMeshImportPayload.useExistingSkeletonForAnimations);

						if (m_SkeletalMeshImportPayload.useExistingSkeletonForAnimations)
						{
							const bool hasSkeleton = m_SkeletalMeshImportPayload.existingSkeletonHandle != AssetHandle(0);
							ImGui::Button(hasSkeleton ? "Skeleton Selected" : "Drop Skeleton Here", ImVec2(220.0f, 0.0f));

							if (ImGui::BeginDragDropTarget())
							{
								if (const ImGuiPayload *dndPayload = ImGui::AcceptDragDropPayload(DND_PAYLOAD_CONTENT_BROWSER_ITEM))
								{
									if (dndPayload->Data && dndPayload->DataSize == sizeof(AssetHandle))
									{
										const AssetHandle droppedHandle = *static_cast<const AssetHandle *>(dndPayload->Data);
										auto project = m_EditorLayer->GetActiveProject();
										if (project)
										{
											const AssetMetaData &metadata = AssetManager::GetInstance()->GetMetaData(droppedHandle);
											if (metadata.type == AssetType::Skeleton)
											{
												m_SkeletalMeshImportPayload.existingSkeletonHandle = droppedHandle;
											}
										}

									}
								}
								ImGui::EndDragDropTarget();
							}

							ImGui::SameLine();
							if (ImGui::Button("Clear Skeleton"))
							{
								m_SkeletalMeshImportPayload.existingSkeletonHandle = AssetHandle(0);
							}

							ImGui::TextDisabled("Handle: %llu", static_cast<uint64_t>(m_SkeletalMeshImportPayload.existingSkeletonHandle));
						}
						ImGui::TreePop();
					}
				}
				ImGui::EndTabItem();
			}
            ImGui::EndTabBar();
            m_PendingTabSelect = false;
        }
    }

    void AssetImporterPanel::DrawTextureImportOptions(const FileImportPayload &payload)
    {
        if (ImGui::TreeNodeEx("Texture Import", ImGuiTreeNodeFlags_DefaultOpen))
        {
            ImGui::TextDisabled("No texture import options yet.");
            ImGui::TreePop();
        }
    }

    void AssetImporterPanel::DrawFontImportOptions(const FileImportPayload &payload)
    {
        if (ImGui::TreeNodeEx("Font Import", ImGuiTreeNodeFlags_DefaultOpen))
        {
            ImGui::TextDisabled("No font import options yet.");
            ImGui::TreePop();
        }
    }

    void AssetImporterPanel::DrawGenericImportOptions(const FileImportPayload &payload)
    {
        if (ImGui::TreeNodeEx("Import##import_tree_node", ImGuiTreeNodeFlags_DefaultOpen))
        {
            ImGui::TextDisabled("No additional import options for this asset type.");
            ImGui::TreePop();
        }
    }

    bool AssetImporterPanel::ProcessImportRequest(const FileImportPayload &payload)
    {
        IGN_PROFILE_FUNCTION();
        auto project = m_EditorLayer->GetActiveProject();
        if (!project)
            return false;

        auto assetManager = AssetManager::GetInstance();
        if (!assetManager)
            return false;

        m_ActiveImportJobs++;

        FileImportPayload jobData = payload;
        auto jobAssetManager = assetManager;
        const AssetType meshImportType = m_MeshImportType;

        StaticMeshImportPayload staticPayload = m_StaticMeshImportPayload;
        staticPayload.targetDirectory = m_TargetDirectory;
        staticPayload.overwriteExisting = false;

        SkeletalMeshImportPayload skeletalPayload = m_SkeletalMeshImportPayload;
        skeletalPayload.targetDirectory = m_TargetDirectory;
        skeletalPayload.overwriteExisting = false;
        skeletalPayload.meshOptions.selectedAnimationIndices.clear();
        if (!skeletalPayload.meshOptions.importAllAnimations)
        {
            for (size_t i = 0; i < m_SelectedAnimationFlags.size(); ++i)
            {
                if (m_SelectedAnimationFlags[i])
                    skeletalPayload.meshOptions.selectedAnimationIndices.push_back(static_cast<int>(i));
            }
        }

        AssetWorker::SubmitJob([this, project, jobAssetManager, jobData, meshImportType, staticPayload, skeletalPayload]() mutable
            {
                IGN_PROFILE_SCOPE("AssetImporterPanel::ProcessImportRequest::SubmitJob");

				auto &metadata = jobData.metadata;
                m_EditorLayer->SetStatusText(std::format("Importing {}...", metadata.filepath.filename().string()));

                switch (metadata.type)
                {
					case AssetType::Mesh:
					{
						if (meshImportType == AssetType::StaticMesh)
						{
							ImportStaticMesh(jobData.metadata.filepath, staticPayload);
						}
						else if (meshImportType == AssetType::SkeletalMesh)
						{
							ImportSkeletalMesh(jobData.metadata.filepath, skeletalPayload);
						}
						else
						{
							LOG_ERROR("[Asset Importer] Invalid mesh import type for file: {}", jobData.metadata.filepath.generic_string());
						}
						break;
					}
				    case AssetType::StaticMesh:
					    ImportStaticMesh(jobData.metadata.filepath, staticPayload);
					    break;
				    case AssetType::SkeletalMesh:
					    ImportSkeletalMesh(jobData.metadata.filepath, skeletalPayload);
					    break;
                    default:
                    {
					    const std::filesystem::path importedPath = PrepareAssetForImport(jobData);

					    if (importedPath.empty())
					    {
						    m_ActiveImportJobs--;
						    return;
					    }

					    const std::filesystem::path relativePath = project->GetProjectRelativeFilepath(importedPath);
					    AssetHandle finalHandle = jobAssetManager->GetAssetHandle(relativePath);
					    if (finalHandle == AssetHandle(0))
					    {
						    finalHandle = AssetHandle();
						    metadata.filepath = relativePath;
						    jobAssetManager->AssignMetaData(finalHandle, metadata);
						    LOG_TRACE("[Asset Importer] Registered asset (not loaded): {} ({})", static_cast<uint64_t>(finalHandle), relativePath.generic_string());
					    }
                        break;
                    }
                }

                m_ActiveImportJobs--;
                m_ImportedItems++;
            });

        return true;
    }

    bool AssetImporterPanel::AdvanceToNextAsset()
    {
        while (m_CurrentTypeQueueIndex < m_ImportTypeOrder.size())
        {
            const AssetType type = m_ImportTypeOrder[m_CurrentTypeQueueIndex];
            auto queueIt = m_ImportQueues.find(type);
            if (queueIt == m_ImportQueues.end() || queueIt->second.empty())
            {
                ++m_CurrentTypeQueueIndex;
                continue;
            }

            m_CurrentAsset = queueIt->second.front();
            queueIt->second.pop();
            m_SkipDialogForSameType = false;
            return true;
        }

        m_CurrentAsset.reset();
        return false;
    }

    void AssetImporterPanel::ResetImportState()
    {
        m_ImportQueues.clear();
        m_ImportTypeOrder.clear();
        m_CurrentTypeQueueIndex = 0;
        m_CurrentAsset.reset();
        m_PendingTabSelect = false;
        m_CachedInspectionPath.clear();
        m_CachedMeshInspection = {};
        m_SelectedAnimationFlags.clear();
        m_SkipDialogForSameType = false;
        m_ShowImporterWindow = false;
        m_TotalImportItems = 0;
        m_ImportedItems = 0;
    }

    void AssetImporterPanel::ImportCurrentAsset()
    {
        if (!m_CurrentAsset.has_value())
            return;

        auto assetManager = AssetManager::GetInstance();
        if (assetManager)
        {
            assetManager->PauseUnloadAssets();
        }

        m_IsImporting = true;
        m_EditorLayer->SetStatusText("Starting import...");

        const FileImportPayload currentPayload = *m_CurrentAsset;
        const AssetType currentType = currentPayload.metadata.type;
        ProcessImportRequest(currentPayload);

        // Process any remaining assets of the same type if the user chose to skip the dialog for same type
        if (m_SkipDialogForSameType)
        {
            auto queueIt = m_ImportQueues.find(currentType);
            if (queueIt != m_ImportQueues.end())
            {
                while (!queueIt->second.empty())
                {
                    FileImportPayload payload = queueIt->second.front();
                    queueIt->second.pop();
                    ProcessImportRequest(payload);
                }
            }
        }

        m_ShowImporterWindow = false;
    }

    void AssetImporterPanel::SkipCurrentAsset()
    {
        m_ImportedItems++;
        AdvanceToNextAsset();
        if (!m_CurrentAsset.has_value())
        {
            ResetImportState();
        }
    }

    std::filesystem::path AssetImporterPanel::PrepareAssetForImport(const FileImportPayload &payload) const
    {
        static std::mutex s_PrepareImportMutex;
        std::lock_guard<std::mutex> lock(s_PrepareImportMutex);

        auto project = m_EditorLayer->GetActiveProject();
        if (!project)
            return {};

        auto assetManager = AssetManager::GetInstance();

        std::error_code ec;
        const std::filesystem::path sourcePath = std::filesystem::weakly_canonical(payload.metadata.filepath, ec);
        if (ec || !std::filesystem::exists(sourcePath))
        {
            LOG_ERROR("[Asset Importer] File does not exist '{}'", payload.metadata.filepath.generic_string());
            return {};
        }

        const std::filesystem::path assetDirectory = std::filesystem::weakly_canonical(project->GetAssetDirectory(), ec);
        if (ec)
            return {};

        if (IsPathWithin(sourcePath, assetDirectory))
        {
            const bool alreadyRegistered = assetManager && (assetManager->GetAssetHandle(sourcePath) != AssetHandle(0));
            if (!alreadyRegistered)
            {
                return sourcePath;
            }
        }

        std::filesystem::path targetDirectory = m_TargetDirectory;
        if (targetDirectory.empty())
            targetDirectory = project->GetAssetDirectory();

        std::filesystem::create_directories(targetDirectory, ec);
        if (ec)
        {
            LOG_ERROR("[Asset Importer] Failed to create target directory '{}'", targetDirectory.generic_string());
            return {};
        }

        const std::filesystem::path destinationPath = AssetImporter::BuildUniqueAssetPath(
            targetDirectory, sourcePath.stem().string(), sourcePath.extension().string(), assetManager);

        std::filesystem::copy_file(sourcePath, destinationPath, std::filesystem::copy_options::overwrite_existing, ec);
        if (ec)
        {
            LOG_ERROR("[Asset Importer] Failed to copy '{}' to '{}': {}", sourcePath.generic_string(), destinationPath.generic_string(), ec.message());
            return {};
        }

        return destinationPath;
    }

	bool AssetImporterPanel::ImportStaticMesh(const std::filesystem::path &filepath, StaticMeshImportPayload payload)
	{
		IGN_PROFILE_FUNCTION();
		auto project = m_EditorLayer->GetActiveProject();
		if (!project)
		{
			return false;
		}

		auto assetManager = AssetManager::GetInstance();
		AssetHandle handle = AssetHandle();

		AssetMetaData sourceMetadata;
		sourceMetadata.filepath = filepath;
		sourceMetadata.type = AssetType::StaticMesh;

        if (payload.targetDirectory.empty())
        {
            payload.targetDirectory = m_TargetDirectory;
        }
        payload.overwriteExisting = false;

		Ref<StaticMesh> importedAsset = AssetImporter::ImportStaticMesh(handle, sourceMetadata, assetManager, payload);
		if (!importedAsset)
		{
			LOG_ERROR("[Asset Importer] Failed to import mesh from {}", filepath.generic_string());
			return false;
		}
        return true;
	}

	bool AssetImporterPanel::ImportSkeletalMesh(const std::filesystem::path &filepath, SkeletalMeshImportPayload payload)
	{
		IGN_PROFILE_FUNCTION();
		auto project = m_EditorLayer->GetActiveProject();
		if (!project)
		{
			return false;
		}

		auto assetManager = AssetManager::GetInstance();
		AssetHandle handle = AssetHandle();

		AssetMetaData sourceMetadata;
		sourceMetadata.filepath = filepath;
		sourceMetadata.type = AssetType::SkeletalMesh;

        if (payload.targetDirectory.empty())
        {
            payload.targetDirectory = m_TargetDirectory;
        }
        payload.overwriteExisting = false;

		Ref<SkeletalMesh> importedAsset = AssetImporter::ImportSkeletalMesh(handle, sourceMetadata, assetManager, payload);
		if (!importedAsset && payload.importMesh)
		{
			LOG_ERROR("[Asset Importer] Failed to import mesh from {}", filepath.generic_string());
			return false;
		}
        return true;
	}

	std::filesystem::path AssetImporterPanel::BuildUniquePath(const std::filesystem::path &directory, const std::string &baseName, const std::string &extension) const
    {
        IGN_PROFILE_FUNCTION();
        return AssetImporter::BuildUniqueAssetPath(directory, baseName, extension, AssetManager::GetInstance());
    }
}
