// Copyright (c) 2026 Evangelion Manuhutu

#include "ignite_pch.hpp"

#include "asset_importer.hpp"
#include "ignite/asset/asset_worker.hpp"

#include "ignite/core/device/device_manager.hpp"
#include "ignite/core/application.hpp"

#include "ignite/audio/fmod_audio.hpp"
#include "ignite/audio/fmod_sound.hpp"
#include "ignite/audio/sound_cue.hpp"
#include "ignite/core/input/enhanced_input.hpp"
#include "ignite/graphics/vfx/vfx_effect.hpp"
#include "ignite/audio/surface_audio_table.hpp"

#include "ignite/project/project.hpp"
#include "ignite/serializer/serializer.hpp"
#include "ignite/serializer/scene_serializer.hpp"
#include "ignite/serializer/binary_serializer.hpp"

#include "ignite/graphics/renderer/scene_renderer.hpp"
#include "ignite/graphics/objects/environment.hpp"
#include "ignite/graphics/objects/mesh.hpp"
#include "ignite/graphics/renderer.hpp"
#include "ignite/graphics/gpu_upload_sync.hpp"
#include "ignite/graphics/ixtex_format.hpp"
#include "ignite/graphics/texture_compressor.hpp"
#include "ignite/core/asset_header.hpp"

#include "ignite/animation/skeleton.hpp"
#include "ignite/animation/skeletal_animation.hpp"
#include "ignite/animation/animation_montage.hpp"
#include "ignite/animation/animation_2d.hpp"
#include "ignite/animation/locomotion.hpp"
#include "ignite/animation/blend_space.hpp"
#include "ignite/animation/animator/animator_controller.hpp"
#include "ignite/animation/animator/animator_controller_2d.hpp"

#include "ignite/graphics/ui/widget_canvas.hpp"
#include "ignite/scene/scene.hpp"
#include "ignite/scene/prefab.hpp"
#include "ignite/world/world_asset.hpp"
#include "ignite/scene/sprite_sheet.hpp"
#include "ignite/graphics/font.hpp"
#include "ignite/scripting/scriptable_object.hpp"
#include "ignite/scripting/lua/lua_script.hpp"
#include "ignite/scripting/csharp_script.hpp"

namespace ignite
{
    namespace
    {
        std::mutex s_UniqueAssetPathMutex;

        std::string ToLowerAsciiCopy(std::string value)
        {
            std::transform(value.begin(), value.end(), value.begin(), [](unsigned char ch)
            {
                return static_cast<char>(std::tolower(ch));
            });
            return value;
        }

        bool Mat4NearEqualAsset(const glm::mat4 &a, const glm::mat4 &b, float eps = 1e-4f)
        {
            for (int c = 0; c < 4; ++c)
                for (int r = 0; r < 4; ++r)
                    if (std::abs(a[c][r] - b[c][r]) > eps)
                        return false;
            return true;
        }

        template<MeshVertex VertexType_T>
        void TransformVerticesByInverse(std::vector<VertexType_T> &vertices, const glm::mat4 &globalMat)
        {
            if (vertices.empty() || Mat4NearEqualAsset(globalMat, glm::mat4(1.0f)))
                return;

            const glm::mat4 invMat = glm::inverse(globalMat);
            const glm::mat3 normalMat = glm::transpose(glm::inverse(glm::mat3(invMat)));
            for (auto &v : vertices)
            {
                v.position = glm::vec3(invMat * glm::vec4(v.position, 1.0f));
                v.normal = glm::normalize(normalMat * v.normal);
                v.tangent = glm::normalize(normalMat * v.tangent);
                v.bitangent = glm::normalize(normalMat * v.bitangent);
            }
        }

        struct OrderedMeshSceneNode
        {
            int originalNodeIdx = -1;
            int parentOrderedIdx = -1;
        };

        template<MeshVertex VertexType_T>
        std::vector<OrderedMeshSceneNode> CollectMeshBearingNodesPreOrder(const MeshScene<VertexType_T> &meshScene)
        {
            const size_t nodeCount = meshScene.nodes.size();
            if (nodeCount == 0)
                return {};

            std::vector<uint8_t> subtreeHasMesh(nodeCount, 0);
            std::vector<uint8_t> visited(nodeCount, 0);

            std::function<bool(int)> checkSubtree = [&](int idx) -> bool
            {
                if (idx < 0 || idx >= static_cast<int>(nodeCount))
                    return false;
                if (visited[idx])
                    return subtreeHasMesh[idx] != 0;

                visited[idx] = 1;
                bool has = !meshScene.nodes[idx].meshes.empty();
                for (int childIdx : meshScene.nodes[idx].children)
                {
                    if (checkSubtree(childIdx))
                        has = true;
                }
                subtreeHasMesh[idx] = has ? 1 : 0;
                return has;
            };

            for (int r : meshScene.roots)
                checkSubtree(r);
            for (size_t i = 0; i < nodeCount; ++i)
                if (!visited[i])
                    checkSubtree(static_cast<int>(i));

            std::vector<OrderedMeshSceneNode> ordered;
            ordered.reserve(nodeCount);
            std::vector<uint8_t> emitted(nodeCount, 0);

            std::function<void(int, int)> emitPreOrder = [&](int nodeIdx, int parentOrdIdx)
            {
                if (nodeIdx < 0 || nodeIdx >= static_cast<int>(nodeCount))
                    return;
                if (emitted[nodeIdx] || !subtreeHasMesh[nodeIdx])
                    return;

                emitted[nodeIdx] = 1;
                const int myOrderedIdx = static_cast<int>(ordered.size());
                ordered.push_back({ nodeIdx, parentOrdIdx });

                for (int childIdx : meshScene.nodes[nodeIdx].children)
                {
                    emitPreOrder(childIdx, myOrderedIdx);
                }
            };

            for (int r : meshScene.roots)
                emitPreOrder(r, -1);
            for (size_t i = 0; i < nodeCount; ++i)
                if (!emitted[i] && meshScene.nodes[i].parent < 0)
                    emitPreOrder(static_cast<int>(i), -1);

            return ordered;
        }

        template<MeshVertex VertexType_T>
        void ImportMeshMaterialsAndTextures(
            MeshScene<VertexType_T> &meshScene,
            const std::filesystem::path &outputRootDirectory,
            const std::string &materialBinExt,
            bool allowOverwrite,
            const StaticMeshImportPayload &payload,
            AssetManager *assetManager,
            Project *project,
            std::unordered_set<std::string> &reservedPaths)
        {
            auto makeSessionKey = [](const std::filesystem::path &dir, const std::string &cleanName, const std::string &ext) -> std::string
            {
                return ToLowerAsciiCopy(dir.lexically_normal().generic_string() + "|" + cleanName + ext);
            };

            auto *reservedPtr = payload.batchSession ? &payload.batchSession->reservedLowerPaths : &reservedPaths;
            std::vector<std::array<AssetHandle, 5>> materialTextureHandles(meshScene.materials.size());
            std::unordered_map<Ref<Texture>, AssetHandle> serializedTextures;

            for (size_t i = 0; i < meshScene.materialTextureMap.size(); ++i)
            {
                auto &textureHandles = materialTextureHandles[i];
                std::fill(textureHandles.begin(), textureHandles.end(), AssetHandle(0));
                if (!payload.importTextures)
                {
                    continue;
                }

                for (size_t j = 0; j < meshScene.materialTextureMap[i].size(); ++j)
                {
                    auto &[idx, name, texture] = meshScene.materialTextureMap[i][j];
                    if (idx < 0 || !texture)
                    {
                        continue;
                    }

                    if (serializedTextures.contains(texture))
                    {
                        LOG_TRACE("[Asset Importer] Texture '{}' already serialized in this run, reusing handle {}", name, static_cast<uint64_t>(serializedTextures[texture]));
                        textureHandles[j] = serializedTextures[texture];
                        continue;
                    }

                    static constexpr std::array<TextureUsage, 5> kSlotUsages =
                    {
                        TextureUsage::DefaultColor, // 0: BaseColor
                        TextureUsage::DefaultColor, // 1: Emissive
                        TextureUsage::ORMPacked,    // 2: MetallicRoughness
                        TextureUsage::NormalMap,    // 3: Normal
                        TextureUsage::MaskLinear,   // 4: Occlusion
                    };

                    const bool isHDR = (texture->GetFormat() == nri::Format::RGBA32_SFLOAT)
                        || (ToLowerAsciiCopy(texture->GetFilepath().extension().string()) == ".exr")
                        || (ToLowerAsciiCopy(texture->GetFilepath().extension().string()) == ".hdr");
                    const TextureUsage texUsage = isHDR
                        ? TextureUsage::HDR
                        : ((j < kSlotUsages.size()) ? kSlotUsages[j] : IxTexIO::InferUsageFromSlotName(name));
                    const std::string textureExtension = ".ixtex";
                    const std::string cleanTexName = AssetImporter::SanitizeAssetName(name, "Texture");

                    std::unique_lock<std::mutex> sessionLock;
                    if (payload.batchSession)
                    {
                        sessionLock = std::unique_lock<std::mutex>(payload.batchSession->mutex);
                    }

                    const std::string sessionKey = makeSessionKey(outputRootDirectory, cleanTexName, textureExtension);
                    if (!allowOverwrite)
                    {
                        if (payload.batchSession && payload.batchMaterialCollision == ImportCollisionPolicy::ReuseExisting)
                        {
                            auto it = payload.batchSession->textureHandles.find(sessionKey);
                            if (it != payload.batchSession->textureHandles.end() && it->second != AssetHandle(0))
                            {
                                LOG_TRACE("[Asset Importer] Batch reusing texture '{}' handle {}", cleanTexName, static_cast<uint64_t>(it->second));
                                texture->handle = it->second;
                                serializedTextures[texture] = it->second;
                                textureHandles[j] = it->second;
                                continue;
                            }
                        }

                        if (payload.existingMaterialCollision == ImportCollisionPolicy::ReuseExisting
                            && (!payload.batchSession || !payload.batchSession->claimedKeys.contains(sessionKey)))
                        {
                            const std::filesystem::path candidatePath = outputRootDirectory / (cleanTexName + textureExtension);
                            const auto relPath = project->GetProjectFilepath(candidatePath);
                            AssetHandle existingHandle = assetManager->GetAssetHandle(relPath);
                            if (existingHandle == AssetHandle(0))
                            {
                                existingHandle = assetManager->GetAssetHandle(candidatePath);
                            }
                            std::error_code existsEc;
                            if (existingHandle == AssetHandle(0) && std::filesystem::exists(candidatePath, existsEc) && !existsEc)
                            {
                                existingHandle = AssetHandle();
                                AssetMetaData existingMD;
                                existingMD.filepath = relPath;
                                existingMD.type = AssetType::Texture;
                                assetManager->AssignMetaData(existingHandle, existingMD);
                            }
                            if (existingHandle != AssetHandle(0))
                            {
                                LOG_INFO("[Asset Importer] Reusing existing texture asset: {} -> {} (Handle: {})", cleanTexName, relPath.generic_string(), static_cast<uint64_t>(existingHandle));
                                if (payload.batchSession)
                                {
                                    payload.batchSession->textureHandles[sessionKey] = existingHandle;
                                    payload.batchSession->claimedKeys.insert(sessionKey);
                                }
                                texture->handle = existingHandle;
                                serializedTextures[texture] = existingHandle;
                                textureHandles[j] = existingHandle;
                                continue;
                            }
                        }
                    }

                    const std::filesystem::path textureOutputFullPath = AssetImporter::BuildUniqueAssetPath(
                        outputRootDirectory,
                        cleanTexName,
                        textureExtension,
                        allowOverwrite ? nullptr : assetManager,
                        reservedPtr,
                        !allowOverwrite);
                    const auto relativeTexturePath = project->GetProjectFilepath(textureOutputFullPath);

                    AssetHandle textureHandle = allowOverwrite ? assetManager->GetAssetHandle(relativeTexturePath) : AssetHandle(0);
                    assetManager->SuppressWatchPath(textureOutputFullPath, 1500);
                    const bool isNewTextureHandle = (textureHandle == AssetHandle(0));
                    if (isNewTextureHandle)
                    {
                        textureHandle = AssetHandle();
                        LOG_INFO("[Asset Importer] Cooking new .ixtex texture asset: {} -> {}", cleanTexName, relativeTexturePath.generic_string());
                    }
                    else
                    {
                        LOG_INFO("[Asset Importer] Re-cooking existing .ixtex texture asset: {} -> {} (Handle: {})", cleanTexName, relativeTexturePath.generic_string(), static_cast<uint64_t>(textureHandle));
                    }

                    TextureCompressionOptions cookOpts{};
                    cookOpts.quality = TextureCompressionQuality::Normal;
                    cookOpts.sRGB = (texUsage == TextureUsage::DefaultColor || texUsage == TextureUsage::ColorAlpha);
                    cookOpts.flip = texture->GetCreateInfo().flip;
                    cookOpts.generateMips = true;
                    cookOpts.addressU = texture->GetCreateInfo().samplerAddressU;
                    cookOpts.addressV = texture->GetCreateInfo().samplerAddressV;
                    cookOpts.addressW = texture->GetCreateInfo().samplerAddressW;
                    cookOpts.filterLinear = texture->GetCreateInfo().samplerLinearFiltering;

                    std::string cookError;
                    bool cookedOk = false;
                    std::error_code srcEc;
                    if (!texture->GetFilepath().empty() && std::filesystem::exists(texture->GetFilepath(), srcEc) && !srcEc)
                    {
                        cookOpts.sourcePath = texture->GetFilepath().generic_string();
                        cookedOk = TextureCompressor::CookFromFile(
                            texture->GetFilepath(),
                            textureOutputFullPath,
                            static_cast<uint64_t>(textureHandle),
                            texUsage,
                            cookOpts,
                            &cookError);
                    }
                    else if (!texture->GetBuffer().empty())
                    {
                        cookOpts.flip = false; // Memory buffer is already in final orientation if prepared
                        cookedOk = TextureCompressor::CookFromMemory(
                            texture->GetBuffer().data(),
                            texture->GetBuffer().size(),
                            static_cast<uint32_t>(texture->GetWidth()),
                            static_cast<uint32_t>(texture->GetHeight()),
                            texture->GetFormat() == nri::Format::RGBA32_SFLOAT,
                            textureOutputFullPath,
                            static_cast<uint64_t>(textureHandle),
                            texUsage,
                            cookOpts,
                            nullptr,
                            &cookError);
                    }
                    else
                    {
                        cookError = "Texture has neither an existing source file nor CPU pixel data";
                    }

                    if (!cookedOk)
                    {
                        LOG_ERROR("[Asset Importer] Failed to cook .ixtex '{}' -> '{}': {}",
                            cleanTexName, textureOutputFullPath.generic_string(), cookError);
                    }
                    assetManager->SuppressWatchPath(textureOutputFullPath, 1500);

                    if (isNewTextureHandle)
                    {
                        AssetMetaData textureMD;
                        textureMD.filepath = relativeTexturePath;
                        textureMD.type = AssetType::Texture;

                        assetManager->AssignAsset(textureHandle, texture);
                        assetManager->AssignMetaData(textureHandle, textureMD);
                    }
                    else
                    {
                        if (Ref<Asset> prevTex = assetManager->TryGetAsset(textureHandle))
                        {
                            assetManager->DeferReleaseResource(prevTex);
                        }
                        assetManager->AssignAsset(textureHandle, texture);
                    }

                    if (payload.batchSession && !allowOverwrite)
                    {
                        payload.batchSession->textureHandles[sessionKey] = textureHandle;
                        payload.batchSession->claimedKeys.insert(sessionKey);
                    }

                    texture->handle = textureHandle;
                    serializedTextures[texture] = textureHandle;
                    textureHandles[j] = textureHandle;
                    if (payload.outUpdatedTextures)
                    {
                        payload.outUpdatedTextures->push_back(textureHandle);
                    }
                }
            }

            for (size_t i = 0; i < meshScene.materials.size(); ++i)
            {
                Ref<Material> &mat = meshScene.materials[i];
                mat->baseColorTextureHandle = materialTextureHandles[i][0];
                mat->emissiveTextureHandle = materialTextureHandles[i][1];
                mat->metallicTextureHandle = materialTextureHandles[i][2];
                mat->roughnessTextureHandle = materialTextureHandles[i][2];
                mat->normalTextureHandle = materialTextureHandles[i][3];
                mat->occlusionTextureHandle = materialTextureHandles[i][4];

                const std::string cleanMaterialName = AssetImporter::SanitizeAssetName(mat->name, "Material");

                std::unique_lock<std::mutex> sessionLock;
                if (payload.batchSession)
                {
                    sessionLock = std::unique_lock<std::mutex>(payload.batchSession->mutex);
                }

                const std::string sessionKey = makeSessionKey(outputRootDirectory, cleanMaterialName, materialBinExt);
                if (!allowOverwrite)
                {
                    if (payload.batchSession && payload.batchMaterialCollision == ImportCollisionPolicy::ReuseExisting)
                    {
                        auto it = payload.batchSession->materialHandles.find(sessionKey);
                        if (it != payload.batchSession->materialHandles.end() && it->second != AssetHandle(0))
                        {
                            LOG_TRACE("[Asset Importer] Batch reusing material '{}' handle {}", cleanMaterialName, static_cast<uint64_t>(it->second));
                            mat->handle = it->second;
                            continue;
                        }
                    }

                    if (payload.existingMaterialCollision == ImportCollisionPolicy::ReuseExisting
                        && (!payload.batchSession || !payload.batchSession->claimedKeys.contains(sessionKey)))
                    {
                        const std::filesystem::path candidatePath = outputRootDirectory / (cleanMaterialName + materialBinExt);
                        const auto relPath = project->GetProjectFilepath(candidatePath);
                        AssetHandle existingHandle = assetManager->GetAssetHandle(relPath);
                        if (existingHandle == AssetHandle(0))
                        {
                            existingHandle = assetManager->GetAssetHandle(candidatePath);
                        }
                        std::error_code existsEc;
                        if (existingHandle == AssetHandle(0) && std::filesystem::exists(candidatePath, existsEc) && !existsEc)
                        {
                            existingHandle = AssetHandle();
                            AssetMetaData existingMD;
                            existingMD.filepath = relPath;
                            existingMD.type = AssetType::Material;
                            assetManager->AssignMetaData(existingHandle, existingMD);
                        }
                        if (existingHandle != AssetHandle(0))
                        {
                            LOG_INFO("[Asset Importer] Reusing existing material asset: {} -> {} (Handle: {})", cleanMaterialName, relPath.generic_string(), static_cast<uint64_t>(existingHandle));
                            if (payload.batchSession)
                            {
                                payload.batchSession->materialHandles[sessionKey] = existingHandle;
                                payload.batchSession->claimedKeys.insert(sessionKey);
                            }
                            mat->handle = existingHandle;
                            continue;
                        }
                    }
                }

                const std::filesystem::path materialBinFullPath = AssetImporter::BuildUniqueAssetPath(
                    outputRootDirectory,
                    cleanMaterialName,
                    materialBinExt,
                    allowOverwrite ? nullptr : assetManager,
                    reservedPtr,
                    !allowOverwrite);

                if (!allowOverwrite)
                {
                    mat->name = materialBinFullPath.stem().string();
                }

                const auto relativeMaterialPath = project->GetProjectFilepath(materialBinFullPath);

                AssetHandle materialHandle = allowOverwrite ? assetManager->GetAssetHandle(relativeMaterialPath) : AssetHandle(0);
                if (materialHandle == AssetHandle(0))
                {
                    materialHandle = AssetHandle();
                }
                mat->handle = materialHandle;

                // Serialize Material (with final handle baked into IGNA/IMAT header)
                assetManager->SuppressWatchPath(materialBinFullPath);
                mat->Serialize(materialBinFullPath);

                AssetMetaData materialMD;
                materialMD.filepath = relativeMaterialPath;
                materialMD.type = AssetType::Material;

                if (Ref<Asset> existingAsset = assetManager->TryGetAsset(materialHandle))
                {
                    if (Ref<Material> existingMat = existingAsset->As<Material>())
                    {
                        auto updatedMat = mat;
                        Application::SubmitToRenderThread([existingMat, updatedMat]()
                        {
                            existingMat->name = updatedMat->name;
                            existingMat->SetType(updatedMat->GetType());
                            existingMat->SetCullMode(updatedMat->GetCullMode());
                            existingMat->baseColorTextureHandle = updatedMat->baseColorTextureHandle;
                            existingMat->emissiveTextureHandle = updatedMat->emissiveTextureHandle;
                            existingMat->metallicTextureHandle = updatedMat->metallicTextureHandle;
                            existingMat->roughnessTextureHandle = updatedMat->roughnessTextureHandle;
                            existingMat->normalTextureHandle = updatedMat->normalTextureHandle;
                            existingMat->occlusionTextureHandle = updatedMat->occlusionTextureHandle;
                            existingMat->gpuData = updatedMat->gpuData;
                            existingMat->InvalidateBindingSet();
                            existingMat->SetDirtyFlag(false);
                            existingMat->SetReadyFlag(true);
                        }, "AssetImporter::UpdateMeshMaterial");
                    }
                    else
                    {
                        assetManager->AssignAsset(materialHandle, mat);
                    }
                }
                else
                {
                    assetManager->AssignAsset(materialHandle, mat);
                }

                assetManager->AssignMetaData(materialHandle, materialMD);
                if (payload.batchSession && !allowOverwrite)
                {
                    payload.batchSession->materialHandles[sessionKey] = materialHandle;
                    payload.batchSession->claimedKeys.insert(sessionKey);
                }
                if (payload.outUpdatedMaterials)
                {
                    payload.outUpdatedMaterials->push_back(materialHandle);
                }
            }
        }
    }

    std::string AssetImporter::SanitizeAssetName(const std::string &name, const std::string &fallback)
    {
        std::string result = name;
        for (char &ch : result)
        {
            const unsigned char uch = static_cast<unsigned char>(ch);
            if (uch < 32 || ch == '/' || ch == '\\' || ch == ':' || ch == '*' || ch == '?' || ch == '"' || ch == '<' || ch == '>' || ch == '|')
            {
                ch = '_';
            }
        }

        const size_t first = result.find_first_not_of(" \t\r\n");
        if (first == std::string::npos)
        {
            return fallback;
        }
        const size_t last = result.find_last_not_of(" \t\r\n");
        result = result.substr(first, last - first + 1);
        return result.empty() ? fallback : result;
    }

    std::filesystem::path AssetImporter::BuildUniqueAssetPath(
        const std::filesystem::path &directory,
        const std::string &baseName,
        const std::string &extension,
        AssetManager *assetManager,
        std::unordered_set<std::string> *reservedLowerPaths,
        bool checkExisting)
    {
        std::lock_guard<std::mutex> lock(s_UniqueAssetPathMutex);

        const std::string cleanBase = SanitizeAssetName(baseName, "Asset");
        std::string cleanExt = extension;
        if (!cleanExt.empty() && cleanExt.front() != '.')
        {
            cleanExt.insert(cleanExt.begin(), '.');
        }

        auto isAvailable = [&](const std::filesystem::path &candidate) -> bool
        {
            if (checkExisting)
            {
                std::error_code ec;
                if (std::filesystem::exists(candidate, ec))
                {
                    return false;
                }
                if (assetManager && assetManager->GetAssetHandle(candidate) != AssetHandle(0))
                {
                    return false;
                }
            }
            if (reservedLowerPaths)
            {
                const std::string key = ToLowerAsciiCopy(candidate.lexically_normal().generic_string());
                if (reservedLowerPaths->contains(key))
                {
                    return false;
                }
            }
            return true;
        };

        std::filesystem::path candidate = directory.empty()
            ? std::filesystem::path(cleanBase + cleanExt)
            : (directory / (cleanBase + cleanExt));

        if (!isAvailable(candidate))
        {
            uint32_t suffix = 1;
            while (true)
            {
                const std::string suffixedName = std::format("{}_{}{}", cleanBase, suffix, cleanExt);
                candidate = directory.empty() ? std::filesystem::path(suffixedName) : (directory / suffixedName);
                if (isAvailable(candidate))
                {
                    break;
                }
                ++suffix;
            }
        }

        if (reservedLowerPaths)
        {
            reservedLowerPaths->insert(ToLowerAsciiCopy(candidate.lexically_normal().generic_string()));
        }

        return candidate;
    }

    static std::unordered_map<AssetType, std::function<Ref<Asset>(AssetHandle, const AssetMetaData &, AssetManager *)>> s_ImportFunctions =
    {
        { AssetType::Audio, AssetImporter::ImportAudio },
        { AssetType::SoundCue, AssetImporter::ImportSoundCue },
        { AssetType::InputAction, AssetImporter::ImportInputAction },
        { AssetType::InputMappingContext, AssetImporter::ImportInputMappingContext },
        { AssetType::VfxEffect, AssetImporter::ImportVfxEffect },
        { AssetType::SurfaceAudioTable, AssetImporter::ImportSurfaceAudioTable },
        { AssetType::Scene, AssetImporter::ImportScene },
        { AssetType::World, AssetImporter::ImportWorld },
        { AssetType::Prefab, AssetImporter::ImportPrefab },
        { AssetType::Texture, [](AssetHandle handle, const AssetMetaData &metadata, AssetManager *assetManager) { 
                    return AssetImporter::ImportTexture(handle, metadata, assetManager); 
                }},
        { AssetType::StaticMesh, [](AssetHandle handle, const AssetMetaData &metadata, AssetManager *assetManager) { 
                    return AssetImporter::ImportStaticMesh(handle, metadata, assetManager); 
                }},
        { AssetType::SkeletalMesh, [](AssetHandle handle, const AssetMetaData &metadata, AssetManager *assetManager) { 
                    return AssetImporter::ImportSkeletalMesh(handle, metadata, assetManager); 
                }},
        { AssetType::Material, AssetImporter::ImportMaterial },
        { AssetType::Material2D, AssetImporter::ImportMaterial2D },
        { AssetType::SpriteSheet, AssetImporter::ImportSpriteSheet },
        { AssetType::Font, AssetImporter::ImportFont },
        { AssetType::Widget, AssetImporter::ImportWidget },
        { AssetType::RmlDocument, AssetImporter::ImportRmlDocument },
        { AssetType::RmlStyleSheet, AssetImporter::ImportRmlStyleSheet },
        { AssetType::Skeleton, AssetImporter::ImportSkeleton },
        { AssetType::SkeletalAnimation, AssetImporter::ImportSkeletalAnimation },
        { AssetType::AnimationMontage, AssetImporter::ImportAnimationMontage },
        { AssetType::BlendSpace, AssetImporter::ImportBlendSpace },
        { AssetType::LocomotionController, AssetImporter::ImportLocomotionController },
        { AssetType::AnimatorController, AssetImporter::ImportAnimatorController },
        { AssetType::Animation2D, AssetImporter::ImportAnimation2D },
        { AssetType::AnimatorController2D, AssetImporter::ImportAnimatorController2D },
        { AssetType::ScriptableObject, AssetImporter::ImportScriptableObject },
        { AssetType::LuaScript, AssetImporter::ImportLuaScript },
        { AssetType::CSharpScript, AssetImporter::ImportCSharpScript },
        { AssetType::Terrain, AssetImporter::ImportTerrain },
    };

    Ref<Asset> AssetImporter::Import(AssetHandle handle, const AssetMetaData &metadata, AssetManager *assetManager)
    {
        // should be always importing with full filepath
        if (auto project = assetManager->LockActiveProject())
        {
            AssetMetaData metadataCopy = metadata;
            metadataCopy.filepath = project->GetProjectFilepath(metadata.filepath);
            if (s_ImportFunctions.contains(metadataCopy.type))
            {
                return s_ImportFunctions.at(metadataCopy.type)(handle, metadataCopy, assetManager);
            }
        }
        
        return nullptr;
    }

    Ref<SpriteSheet> AssetImporter::ImportSpriteSheet(AssetHandle handle, const AssetMetaData &metadata, AssetManager *assetManager)
    {
        if (!std::filesystem::exists(metadata.filepath))
        {
            LOG_ERROR("File does not exists {0}", metadata.filepath.generic_string());
            return nullptr;
        }

        Ref<SpriteSheet> spriteSheet = SpriteSheet::Deserialize(metadata.filepath);
        if (spriteSheet)
        {
            spriteSheet->handle = handle;
            spriteSheet->SetReadyFlag(true);
            spriteSheet->SetDirtyFlag(false);
        }

        return spriteSheet;
    }

    Ref<Font> AssetImporter::ImportFont(AssetHandle handle, const AssetMetaData &metadata, AssetManager *assetManager)
    {
        if (!assetManager)
            return nullptr;

        auto project = assetManager->LockActiveProject();
        if (!project)
            return nullptr;

        std::filesystem::path fontFilepath = metadata.filepath;
        if (!std::filesystem::exists(fontFilepath))
        {
            fontFilepath = project->GetProjectFilepath(metadata.filepath);
        }

        if (!std::filesystem::exists(fontFilepath))
        {
            LOG_ERROR("File does not exists {0}", metadata.filepath.generic_string());
            return nullptr;
        }

        Ref<Font> font = Font::Create(fontFilepath, false);
        if (font)
        {
            font->handle = handle;
            font->SetDirtyFlag(false);
        }

        return font;
    }

    Ref<WidgetCanvas> AssetImporter::ImportWidget(AssetHandle handle, const AssetMetaData &metadata, AssetManager *assetManager)
    {
        if (!std::filesystem::exists(metadata.filepath))
        {
            LOG_ERROR("File does not exists {0}", metadata.filepath.generic_string());
            return nullptr;
        }

        Ref<WidgetCanvas> widget = WidgetCanvas::Deserialize(metadata.filepath);
        if (widget)
        {
            widget->handle = handle;
            widget->SetDirtyFlag(false);
            widget->SetReadyFlag(true);
        }

        return widget;
    }

    Ref<WidgetCanvas> AssetImporter::ImportRmlDocument(AssetHandle handle, const AssetMetaData &metadata, AssetManager *assetManager)
    {
        (void)assetManager;
        if (!std::filesystem::exists(metadata.filepath))
        {
            LOG_ERROR("File does not exists {0}", metadata.filepath.generic_string());
            return nullptr;
        }

        Ref<WidgetCanvas> widget = CreateRef<WidgetCanvas>(nullptr);
        widget->handle = handle;
        widget->SetName(metadata.filepath.stem().string());
        widget->SetRmlDocumentPath(metadata.filepath.generic_string());
        widget->SetDirtyFlag(false);
        widget->SetReadyFlag(true);
        return widget;
    }

    Ref<Asset> AssetImporter::ImportRmlStyleSheet(AssetHandle handle, const AssetMetaData &metadata, AssetManager *assetManager)
    {
        (void)assetManager;
        if (!std::filesystem::exists(metadata.filepath))
        {
            LOG_ERROR("File does not exists {0}", metadata.filepath.generic_string());
            return nullptr;
        }

        Ref<Asset> sheet = CreateRef<Asset>();
        sheet->handle = handle;
        sheet->SetSourcePath(metadata.filepath);
        sheet->SetDirtyFlag(false);
        sheet->SetReadyFlag(true);
        return sheet;
    }

    void AssetImporter::ImportAsync(AssetHandle handle, const AssetMetaData &metadata, AssetManager *assetManager, std::function<void(Ref<Asset>, AssetHandle)> callback)
    {
        if (!assetManager)
            return;
        
        AssetWorker::SubmitJob([handle, metadata, assetManager, callback]()
        {
            // should be always importing with full filepath
            AssetMetaData metadataCopy = metadata;
        
            auto project = assetManager->LockActiveProject();
            if (!project)
                return;

            metadataCopy.filepath = project->GetProjectFilepath(metadata.filepath);

            Ref<Asset> asset;
            if (s_ImportFunctions.contains(metadataCopy.type))
            {
                asset = s_ImportFunctions.at(metadataCopy.type)(handle, metadataCopy, assetManager);
            }

            if (asset)
            {
                callback(asset, handle);
            }
        });
    }

    Ref<AnimationMontage> AssetImporter::ImportAnimationMontage(AssetHandle handle, const AssetMetaData &metadata, AssetManager *assetManager)
    {
        Ref<AnimationMontage> asset = AnimationMontage::Deserialize(metadata.filepath);
        if (asset)
        {
            asset->handle = handle;
            asset->SetReadyFlag(true);
        }
        return asset;
    }

    Ref<BlendSpace> AssetImporter::ImportBlendSpace(AssetHandle handle, const AssetMetaData &metadata, AssetManager *assetManager)
    {
        Ref<BlendSpace> asset = BlendSpace::Deserialize(metadata.filepath);
        if (asset)
        {
            asset->handle = handle;
            asset->SetSkeletonAssetHandle(asset->GetSkeletonAssetHandle());
            asset->SetReadyFlag(true);
        }
        return asset;
    }

    Ref<LocomotionController> AssetImporter::ImportLocomotionController(AssetHandle handle, const AssetMetaData &metadata, AssetManager *assetManager)
    {
        Ref<LocomotionController> asset = LocomotionController::Deserialize(metadata.filepath);
        if (asset)
        {
            asset->handle = handle;
            asset->SetReadyFlag(true);
        }
        return asset;
    }

    Ref<SkeletalMesh> AssetImporter::ImportSkeletalMesh(AssetHandle handle, const AssetMetaData &metadata, AssetManager *assetManager, const SkeletalMeshImportPayload &payload)
    {
        if (!std::filesystem::exists(metadata.filepath))
        {
            LOG_ERROR("File does not exists {0}", metadata.filepath.generic_string());
            return nullptr;
        }

        const auto skeletalMeshBinExt = GetAssetExtensionFromType(AssetType::SkeletalMesh);
        const auto skeletonBinExt = GetAssetExtensionFromType(AssetType::Skeleton);
        const auto animationBinExt = GetAssetExtensionFromType(AssetType::SkeletalAnimation);
        const auto materialBinExt = GetAssetExtensionFromType(AssetType::Material);

        auto project = assetManager->LockActiveProject();
        if (!project)
            return nullptr;

        const std::filesystem::path projectAssetPath = project->GetAssetDirectory();
        const std::filesystem::path outputRootDirectory = payload.targetDirectory.empty() ? projectAssetPath : payload.targetDirectory;
        const std::filesystem::path filename = metadata.filepath.stem();

        auto resolveTrackedSourcePath = [&project](const std::filesystem::path &sourceFile) -> std::filesystem::path
        {
            std::error_code ec;
            std::filesystem::path absSource = std::filesystem::absolute(sourceFile, ec).lexically_normal();
            if (ec)
                absSource = sourceFile.lexically_normal();
            return project->GetProjectRelativeFilepath(absSource);
        };

        Ref<SkeletalMesh> asset;

        auto prepareMeshGpuAndMaterials = [assetManager, project](const Ref<SkeletalMesh> &mesh)
        {
            if (!mesh)
                return;

            for (const auto &mesh : mesh->GetMeshInstances())
            {
                AssetHandle materialHandle = mesh->GetMaterialAssetHandle();
                AssetMetaData materialMetadata = assetManager->GetMetaData(materialHandle);
                if (materialMetadata.type == AssetType::Material)
                {
                    // Avoid overwriting an already-loaded material from a background mesh import,
                    // which could destroy live GPU resources while they are referenced by active command buffers.
                    if (assetManager->TryGetAsset(materialHandle))
                        continue;

                    const auto &materialFilepath = project->GetProjectFilepath(materialMetadata.filepath);
                    Ref<Material> material = Material::Deserialize(materialFilepath);
                    assetManager->AssignAsset(materialHandle, material);
                }
            }
        };

        if (metadata.filepath.extension() == skeletalMeshBinExt)
        {
            asset = SkeletalMesh::Deserialize(metadata.filepath);
            if (asset)
            {
                asset->handle = handle;
                asset->SetSourcePath(Asset::ReadSourcePathFromMetaFile(metadata.filepath));
                prepareMeshGpuAndMaterials(asset);
                asset->CalculateLocalAABB();
            }
            return asset;
        }

        const bool allowOverwrite = payload.overwriteExisting || !payload.outputMeshPath.empty();
        if (!allowOverwrite && (handle == AssetHandle(0) || assetManager->IsAssetHandleValid(handle)))
        {
            handle = AssetHandle();
        }

        std::unordered_set<std::string> reservedPaths;
        const std::string cleanMeshStem = SanitizeAssetName(filename.string(), "SkeletalMesh");
        std::filesystem::path meshBinaryPath;
        if (!payload.outputMeshPath.empty())
        {
            meshBinaryPath = payload.outputMeshPath;
            reservedPaths.insert(ToLowerAsciiCopy(meshBinaryPath.lexically_normal().generic_string()));
        }
        else if (allowOverwrite)
        {
            meshBinaryPath = BuildUniqueAssetPath(outputRootDirectory, cleanMeshStem, skeletalMeshBinExt, nullptr, &reservedPaths, false);
        }
        else
        {
            meshBinaryPath = BuildUniqueAssetPath(outputRootDirectory, cleanMeshStem, skeletalMeshBinExt, assetManager, &reservedPaths, true);
        }

        const std::filesystem::path skeletonPath = BuildUniqueAssetPath(
            outputRootDirectory,
            cleanMeshStem,
            skeletonBinExt,
            allowOverwrite ? nullptr : assetManager,
            &reservedPaths,
            !allowOverwrite);
        const std::filesystem::path meshRelativePath = project->GetProjectFilepath(meshBinaryPath);
        if (handle == AssetHandle(0))
        {
            handle = allowOverwrite ? assetManager->GetAssetHandle(meshRelativePath) : AssetHandle(0);
            if (handle == AssetHandle(0))
                handle = AssetHandle();
        }

        // Fast path: use cached binaries generated in dedicated folders when overwriting/reusing in-place.
        if (!payload.forceRebuild && allowOverwrite && std::filesystem::exists(meshBinaryPath) && std::filesystem::exists(skeletonPath))
        {
            asset = SkeletalMesh::Deserialize(meshBinaryPath);
            if (!asset)
            {
                return nullptr;
            }
            asset->SetSourcePath(Asset::ReadSourcePathFromMetaFile(meshBinaryPath));

            // skeleton
            AssetMetaData skeletonMD;
            skeletonMD.filepath = project->GetProjectFilepath(skeletonPath);
            skeletonMD.type = AssetType::Skeleton;

            AssetHandle skeletonHandle = assetManager->GetAssetHandle(skeletonMD.filepath);
            if (skeletonHandle == AssetHandle(0))
            {
                skeletonHandle = AssetHandle();
            }

            Ref<Skeleton> skeletonAsset = Skeleton::Deserialize(skeletonPath);
            if (skeletonAsset)
            {
                skeletonAsset->handle = skeletonHandle;
                assetManager->AssignMetaData(skeletonHandle, skeletonMD);
                assetManager->AssignAsset(skeletonHandle, skeletonAsset);
            }

            // animations
            std::vector<std::filesystem::path> animationFiles;
            if (std::filesystem::exists(outputRootDirectory))
            {
                for (const auto &entry : std::filesystem::directory_iterator(outputRootDirectory.string()))
                {
                    if (entry.is_regular_file() && entry.path().extension() == animationBinExt)
                    {
                        animationFiles.push_back(entry.path().string());
                    }
                }
            }

            std::sort(animationFiles.begin(), animationFiles.end());

            for (const auto &animationPath : animationFiles)
            {
                AssetMetaData animationMD;
                animationMD.filepath = project->GetProjectFilepath(animationPath);
                animationMD.type = AssetType::SkeletalAnimation;

                AssetHandle animationHandle = assetManager->GetAssetHandle(animationMD.filepath);
                if (animationHandle == AssetHandle(0))
                {
                    animationHandle = AssetHandle();
                }

                Ref<SkeletalAnimation> animationAsset = SkeletalAnimation::Deserialize(animationPath);
                if (!animationAsset)
                {
                    continue;
                }

                animationAsset->SetSkeletonHandle(skeletonHandle ? skeletonHandle : AssetHandle(0));

                animationAsset->handle = animationHandle;
                assetManager->AssignMetaData(animationHandle, animationMD);
                assetManager->AssignAsset(animationHandle, animationAsset);
            }

            asset->handle = handle;
            prepareMeshGpuAndMaterials(asset);
            asset->CalculateLocalAABB();
            return asset;
        }

        // Load from .FBX/.GLTF/.GLB
        MeshImportOptions importOpts = payload.meshOptions;
        importOpts.importMaterials = payload.importMaterials;
        importOpts.importTextures = payload.importTextures;
        importOpts.combineMeshes = payload.combineMeshes;
        importOpts.generatePrefab = payload.generatePrefab;

        AssetWorker::ReportStatus("Parsing skeletal mesh...", 0.15f);
        MeshScene<VertexMeshAnim> meshScene;
        MeshLoader::LoadSceneGraph(metadata.filepath.generic_string(), meshScene, assetManager, importOpts);

        std::error_code dirEc;
        if (!std::filesystem::exists(outputRootDirectory, dirEc))
            std::filesystem::create_directories(outputRootDirectory, dirEc);

        // Import textures and materials from the same parse used for skeleton/animation,
        // so bone IDs and skeleton mapping stay consistent.
        if (payload.importMaterials)
        {
            AssetWorker::ReportStatus("Importing materials and textures...", 0.45f);
            LOG_INFO("[Asset Importer] Importing materials and textures for SkeletalMesh: {} materials to process", meshScene.materials.size());
            ImportMeshMaterialsAndTextures(meshScene, outputRootDirectory, materialBinExt, allowOverwrite, payload, assetManager, project.get(), reservedPaths);
        }

        asset = SkeletalMesh::Create();
        std::unordered_map<const SkeletalMeshInstance *, int> instanceToFlatIndex;
        if (payload.importMesh)
        {
            for (size_t meshIdx = 0; meshIdx < meshScene.flatMeshes.size(); ++meshIdx)
            {
                Ref<SkeletalMeshInstance> m = meshScene.flatMeshes[meshIdx];

                if (payload.importMaterials && meshScene.materialMap.contains(static_cast<int>(meshIdx)))
                {
                    const int matIdx = meshScene.materialMap[static_cast<int>(meshIdx)];
                    if (matIdx >= 0 && matIdx < static_cast<int>(meshScene.materials.size()))
                    {
                        Ref<Material> mat = meshScene.materials[matIdx];
                        m->SetMaterial(mat->handle);
                    }
                }
                instanceToFlatIndex[m.get()] = static_cast<int>(asset->GetMeshInstances().size());
                asset->AddMeshInstance(m);
            }
        }

        // Skeleton
        AssetHandle registeredSkeletonHandle = AssetHandle(0);
        if (payload.importSkeleton && meshScene.skeleton)
        {
            const std::filesystem::path skeletonRelPath = project->GetProjectFilepath(skeletonPath);
            AssetHandle skeletonHandle = allowOverwrite ? assetManager->GetAssetHandle(skeletonRelPath) : AssetHandle(0);
            if (skeletonHandle == AssetHandle(0))
            {
                skeletonHandle = AssetHandle();
            }
            meshScene.skeleton->handle = skeletonHandle;

            // Serialize skeleton (with final handle baked into IGNA/SKEL header)
            assetManager->SuppressWatchPath(skeletonPath);
            meshScene.skeleton->Serialize(skeletonPath);

            AssetMetaData skeletonMD;
            skeletonMD.filepath = skeletonRelPath;
            skeletonMD.type = AssetType::Skeleton;

            assetManager->AssignAsset(skeletonHandle, meshScene.skeleton);
            assetManager->AssignMetaData(skeletonHandle, skeletonMD);

            asset->SetSkeleton(skeletonHandle);
            registeredSkeletonHandle = skeletonHandle;
        }

        // Animations
        if (payload.importAnimations)
        {
            AssetWorker::ReportStatus("Importing animations...", 0.72f);
            const bool remapToExistingSkeleton = (payload.useExistingSkeletonForAnimations && payload.existingSkeletonHandle != AssetHandle(0));
            const AssetHandle targetSkeletonHandle = remapToExistingSkeleton
                ? payload.existingSkeletonHandle
                : (meshScene.skeleton ? meshScene.skeleton->handle : AssetHandle(0));
            Ref<Skeleton> targetSkeleton = remapToExistingSkeleton
                ? assetManager->GetAsset<Skeleton>(targetSkeletonHandle)
                : nullptr;

            for (size_t i = 0; i < meshScene.animations.size(); ++i)
            {
                Ref<SkeletalAnimation> animation = meshScene.animations[i];
                if (!animation)
                {
                    continue;
                }

                // Remap channel joint IDs by bone name when targeting an existing skeleton.
                if (targetSkeleton && !targetSkeleton->joints.empty())
                {
                    std::unordered_map<int, AnimationChannel> remappedChannels;
                    remappedChannels.reserve(animation->channels.size());
                    for (auto &[srcIdx, ch] : animation->channels)
                    {
                        std::string jName = ch.jointName;
                        if (jName.empty() && meshScene.skeleton && srcIdx >= 0 && static_cast<size_t>(srcIdx) < meshScene.skeleton->joints.size())
                        {
                            jName = meshScene.skeleton->joints[static_cast<size_t>(srcIdx)].name;
                            ch.jointName = jName;
                        }
                        if (auto it = targetSkeleton->nameToJointMap.find(jName); it != targetSkeleton->nameToJointMap.end())
                        {
                            remappedChannels[it->second] = std::move(ch);
                        }
                    }
                    if (!remappedChannels.empty())
                    {
                        animation->channels = std::move(remappedChannels);
                    }
                }
                else if (meshScene.skeleton)
                {
                    // Ensure jointName is always populated on every channel before serializing.
                    for (auto &[srcIdx, ch] : animation->channels)
                    {
                        if (ch.jointName.empty() && srcIdx >= 0 && static_cast<size_t>(srcIdx) < meshScene.skeleton->joints.size())
                        {
                            ch.jointName = meshScene.skeleton->joints[static_cast<size_t>(srcIdx)].name;
                        }
                    }
                }

                animation->SetSkeletonHandle(targetSkeletonHandle);

                const std::string cleanAnimName = SanitizeAssetName(animation->name, "Animation");
                const std::filesystem::path animationPath = BuildUniqueAssetPath(
                    outputRootDirectory,
                    cleanAnimName,
                    animationBinExt,
                    allowOverwrite ? nullptr : assetManager,
                    &reservedPaths,
                    !allowOverwrite);

                const std::filesystem::path animRelPath = project->GetProjectFilepath(animationPath);
                AssetHandle animationHandle = allowOverwrite ? assetManager->GetAssetHandle(animRelPath) : AssetHandle(0);
                if (animationHandle == AssetHandle(0))
                {
                    animationHandle = AssetHandle();
                }
                animation->handle = animationHandle;

                assetManager->SuppressWatchPath(animationPath);
                animation->Serialize(animationPath);

                AssetMetaData animationMD;
                animationMD.filepath = animRelPath;
                animationMD.type = AssetType::SkeletalAnimation;

                assetManager->AssignAsset(animationHandle, animation);
                assetManager->AssignMetaData(animationHandle, animationMD);
            }
        }

        asset->handle = handle;
        asset->SetSourcePath(payload.trackSourceAsset ? resolveTrackedSourcePath(metadata.filepath) : std::filesystem::path{});

        if (payload.importMesh)
        {
            const std::vector<OrderedMeshSceneNode> orderedNodes = CollectMeshBearingNodesPreOrder(meshScene);
            std::vector<MeshHierarchyNode> hierarchyNodes;
            hierarchyNodes.reserve(orderedNodes.size());
            for (const OrderedMeshSceneNode &ord : orderedNodes)
            {
                const MeshNode<VertexMeshAnim> &srcNode = meshScene.nodes[ord.originalNodeIdx];
                MeshHierarchyNode hNode;
                hNode.name = srcNode.name;
                hNode.parentIndex = ord.parentOrderedIdx;
                hNode.localTransform = srcNode.local;
                if (!srcNode.meshes.empty())
                {
                    auto it = instanceToFlatIndex.find(srcNode.meshes[0].get());
                    if (it != instanceToFlatIndex.end())
                        hNode.meshInstanceIndex = it->second;
                }
                hierarchyNodes.push_back(std::move(hNode));
            }
            asset->SetHierarchyNodes(hierarchyNodes);

            AssetHandle generatedPrefabHandle = AssetHandle(0);
            if (importOpts.generatePrefab && !importOpts.combineMeshes && !orderedNodes.empty())
            {
                const std::filesystem::path partsDir = outputRootDirectory / (cleanMeshStem + "_Parts");
                std::filesystem::create_directories(partsDir, dirEc);

                const bool hasSkeleton = (meshScene.skeleton != nullptr);
                std::vector<PrefabMeshNodeBuildEntry> prefabEntries;
                prefabEntries.reserve(orderedNodes.size());

                for (size_t i = 0; i < orderedNodes.size(); ++i)
                {
                    const OrderedMeshSceneNode &ord = orderedNodes[i];
                    const MeshNode<VertexMeshAnim> &srcNode = meshScene.nodes[ord.originalNodeIdx];

                    PrefabMeshNodeBuildEntry entry;
                    entry.name = srcNode.name.empty() ? std::format("{}_Part_{}", cleanMeshStem, i) : srcNode.name;
                    entry.parentIndex = hasSkeleton ? -1 : ord.parentOrderedIdx;
                    entry.localTransform = hasSkeleton ? glm::mat4(1.0f) : srcNode.local;
                    entry.isSkeletal = true;

                    if (!srcNode.meshes.empty())
                    {
                        Ref<SkeletalMesh> partMesh = SkeletalMesh::Create();
                        partMesh->SetSourcePath(asset->GetSourcePath());
                        if (registeredSkeletonHandle != AssetHandle(0))
                            partMesh->SetSkeleton(registeredSkeletonHandle);

                        for (const auto &srcInst : srcNode.meshes)
                        {
                            if (!srcInst || !srcInst->GetPrimitive())
                                continue;

                            std::vector<VertexMeshAnim> partVerts = srcInst->GetPrimitive()->vertices;
                            if (!hasSkeleton && importOpts.bakeNodeTransforms)
                            {
                                TransformVerticesByInverse(partVerts, srcNode.global);
                            }

                            auto partPrim = MeshPrimitive<VertexMeshAnim>::Create(partVerts, srcInst->GetPrimitive()->indices);
                            auto partInst = SkeletalMeshInstance::Create(srcInst->GetName(), partPrim);
                            partInst->SetMaterial(srcInst->GetMaterialAssetHandle());
                            partInst->linkedJointIndex = srcInst->linkedJointIndex;
                            partInst->isSkinned = srcInst->isSkinned;
                            partMesh->AddMeshInstance(partInst);
                        }

                        partMesh->CalculateLocalAABB();

                        const std::string partBaseName = SanitizeAssetName(entry.name, "Part");
                        const std::filesystem::path partPath = BuildUniqueAssetPath(
                            partsDir,
                            partBaseName,
                            skeletalMeshBinExt,
                            allowOverwrite ? nullptr : assetManager,
                            &reservedPaths,
                            !allowOverwrite);
                        const std::filesystem::path partRelPath = project->GetProjectFilepath(partPath);
                        AssetHandle partHandle = allowOverwrite ? assetManager->GetAssetHandle(partRelPath) : AssetHandle(0);
                        if (partHandle == AssetHandle(0))
                            partHandle = AssetHandle();

                        partMesh->handle = partHandle;
                        assetManager->SuppressWatchPath(partPath);
                        partMesh->Serialize(partPath);
                        assetManager->AssignMetaData(partHandle, { partRelPath, AssetType::SkeletalMesh });
                        assetManager->AssignAsset(partHandle, partMesh);

                        entry.meshHandle = partHandle;
                    }

                    prefabEntries.push_back(std::move(entry));
                }

                if (Ref<Prefab> generatedPrefab = Prefab::CreateFromMeshHierarchy(cleanMeshStem, prefabEntries, project.get()))
                {
                    const auto prefabExt = GetAssetExtensionFromType(AssetType::Prefab);
                    const std::filesystem::path prefabPath = BuildUniqueAssetPath(
                        outputRootDirectory,
                        cleanMeshStem,
                        prefabExt,
                        allowOverwrite ? nullptr : assetManager,
                        &reservedPaths,
                        !allowOverwrite);
                    const std::filesystem::path prefabRelPath = project->GetProjectFilepath(prefabPath);

                    generatedPrefabHandle = allowOverwrite ? assetManager->GetAssetHandle(prefabRelPath) : AssetHandle(0);
                    if (generatedPrefabHandle == AssetHandle(0))
                        generatedPrefabHandle = AssetHandle();

                    generatedPrefab->handle = generatedPrefabHandle;
                    assetManager->SuppressWatchPath(prefabPath);
                    generatedPrefab->Serialize(prefabPath);
                    assetManager->AssignMetaData(generatedPrefabHandle, { prefabRelPath, AssetType::Prefab });
                    assetManager->AssignAsset(generatedPrefabHandle, generatedPrefab);

                    asset->SetPrefabHandle(generatedPrefabHandle);
                    if (payload.outGeneratedPrefabHandle)
                        *payload.outGeneratedPrefabHandle = generatedPrefabHandle;
                }
            }

            {
                MeshLODSettings lodSettings = MeshLODSettings::Default();
                lodSettings.optimizeOnImport = importOpts.optimizeMesh;
                lodSettings.autoGenerateLODs = importOpts.generateLODs;
                lodSettings.lodCount = std::clamp(importOpts.lodCount, 1u, 8u);
                asset->SetLODSettings(lodSettings);
                if (importOpts.optimizeMesh)
                {
                    asset->OptimizeMesh();
                }
                else if (importOpts.generateLODs && lodSettings.lodCount > 1)
                {
                    asset->GenerateLODs(&lodSettings);
                }
            }

            prepareMeshGpuAndMaterials(asset);
            assetManager->SuppressWatchPath(meshBinaryPath);
            asset->Serialize(meshBinaryPath);
            asset->CalculateLocalAABB();

            const std::filesystem::path metaPath = Asset::GetMetaFilePath(meshBinaryPath);
            assetManager->SuppressWatchPath(metaPath);
            asset->SerializeMetaFile(metaPath, [&payload](Serializer &sr)
            {
                sr.AddKeyValue("ImportMaterials", payload.importMaterials);
                sr.AddKeyValue("ImportSkeleton", payload.importSkeleton);
                sr.AddKeyValue("ImportAnimations", payload.importAnimations);
            });

            if (Ref<Asset> existingAsset = assetManager->TryGetAsset(handle))
            {
                if (Ref<SkeletalMesh> existingMesh = existingAsset->As<SkeletalMesh>())
                {
                    auto newInstances = asset->GetMeshInstances();
                    const AssetHandle newSkelHandle = asset->GetSkeletonHandle();
                    const AssetHandle newAnimHandle = asset->GetAnimatorHandle();
                    const AssetHandle newPrefabHandle = asset->GetPrefabHandle();
                    const auto newHierarchyNodes = asset->GetHierarchyNodes();
                    const std::filesystem::path newSourcePath = asset->GetSourcePath();
                    Application::SubmitToRenderThread([assetManager, existingMesh, newInstances = std::move(newInstances), newSkelHandle, newAnimHandle, newPrefabHandle, newHierarchyNodes, newSourcePath]() mutable
                    {
                        auto oldInstances = std::make_shared<std::vector<Ref<SkeletalMeshInstance>>>(existingMesh->GetMeshInstances());
                        existingMesh->SetMeshInstances(newInstances);
                        existingMesh->SetHierarchyNodes(newHierarchyNodes);
                        if (newPrefabHandle != AssetHandle(0))
                            existingMesh->SetPrefabHandle(newPrefabHandle);
                        if (newSkelHandle != AssetHandle(0))
                            existingMesh->SetSkeleton(newSkelHandle);
                        if (newAnimHandle != AssetHandle(0))
                            existingMesh->SetAnimator(newAnimHandle);
                        existingMesh->SetSourcePath(newSourcePath);
                        existingMesh->CalculateLocalAABB();
                        existingMesh->SetReadyFlag(true);
                        assetManager->DeferReleaseResource(std::move(oldInstances));
                    }, "AssetImporter::UpdateSkeletalMesh");
                    asset = existingMesh;
                }
                else
                {
                    assetManager->AssignAsset(handle, asset);
                }
            }
            else
            {
                assetManager->AssignAsset(handle, asset);
            }

            assetManager->AssignMetaData(handle, { meshRelativePath, AssetType::SkeletalMesh });
            if (payload.trackSourceAsset)
                assetManager->TrackMeshSourceAsset(handle);
            else
                assetManager->UntrackMeshSourceAsset(handle);
        }

        return asset;
    }

    Ref<StaticMesh> AssetImporter::ImportStaticMesh(AssetHandle handle, const AssetMetaData &metadata, AssetManager *assetManager, const StaticMeshImportPayload &payload)
    {
        if (!std::filesystem::exists(metadata.filepath))
        {
            LOG_ERROR("File does not exists {0}", metadata.filepath.generic_string());
            return nullptr;
        }

        const auto staticMeshBinExt = GetAssetExtensionFromType(AssetType::StaticMesh);
        const auto materialBinExt = GetAssetExtensionFromType(AssetType::Material);

        auto project = assetManager->LockActiveProject();
        if (!project)
            return nullptr;

        const std::filesystem::path projectAssetPath = project->GetAssetDirectory();
        const std::filesystem::path outputRootDirectory = payload.targetDirectory.empty() ? projectAssetPath : payload.targetDirectory;
        const std::filesystem::path filename = metadata.filepath.stem();

        auto resolveTrackedSourcePath = [&project](const std::filesystem::path &sourceFile) -> std::filesystem::path
        {
            std::error_code ec;
            std::filesystem::path absSource = std::filesystem::absolute(sourceFile, ec).lexically_normal();
            if (ec)
                absSource = sourceFile.lexically_normal();
            return project->GetProjectRelativeFilepath(absSource);
        };

        Ref<StaticMesh> asset;

        auto prepareMeshGpuAndMaterials = [assetManager, project](const Ref<StaticMesh> &mesh)
        {
            if (!mesh)
                return;

            for (const auto &mesh : mesh->GetMeshInstances())
            {
                AssetHandle materialHandle = mesh->GetMaterialAssetHandle();
                AssetMetaData materialMetadata = assetManager->GetMetaData(materialHandle);
                if (materialMetadata.type == AssetType::Material)
                {
                    // Avoid overwriting an already-loaded material from a background mesh import,
                    // which could destroy live GPU resources while they are referenced by active command buffers.
                    if (assetManager->TryGetAsset(materialHandle))
                        continue;

                    const auto &materialFilepath = project->GetProjectFilepath(materialMetadata.filepath);
                    Ref<Material> material = Material::Deserialize(materialFilepath);
                    assetManager->AssignAsset(materialHandle, material);
                }
            }
        };

        if (metadata.filepath.extension() == staticMeshBinExt)
        {
            asset = StaticMesh::Deserialize(metadata.filepath);
            if (asset)
            {
                asset->handle = handle;
                asset->SetSourcePath(Asset::ReadSourcePathFromMetaFile(metadata.filepath));
                prepareMeshGpuAndMaterials(asset);
                asset->CalculateLocalAABB();
            }
            return asset;
        }

        const bool allowOverwrite = payload.overwriteExisting || !payload.outputMeshPath.empty();
        if (!allowOverwrite && (handle == AssetHandle(0) || assetManager->IsAssetHandleValid(handle)))
        {
            handle = AssetHandle();
        }

        std::unordered_set<std::string> reservedPaths;
        const std::string cleanMeshStem = SanitizeAssetName(filename.string(), "StaticMesh");
        std::filesystem::path meshBinaryPath;
        if (!payload.outputMeshPath.empty())
        {
            meshBinaryPath = payload.outputMeshPath;
            reservedPaths.insert(ToLowerAsciiCopy(meshBinaryPath.lexically_normal().generic_string()));
        }
        else if (allowOverwrite)
        {
            meshBinaryPath = BuildUniqueAssetPath(outputRootDirectory, cleanMeshStem, staticMeshBinExt, nullptr, &reservedPaths, false);
        }
        else
        {
            meshBinaryPath = BuildUniqueAssetPath(outputRootDirectory, cleanMeshStem, staticMeshBinExt, assetManager, &reservedPaths, true);
        }
        const std::filesystem::path meshRelativePath = project->GetProjectFilepath(meshBinaryPath);
        if (handle == AssetHandle(0))
        {
            handle = allowOverwrite ? assetManager->GetAssetHandle(meshRelativePath) : AssetHandle(0);
            if (handle == AssetHandle(0))
                handle = AssetHandle();
        }

        // Fast path: use cached binaries generated in dedicated folders when overwriting/reusing in-place.
        if (!payload.forceRebuild && allowOverwrite && std::filesystem::exists(meshBinaryPath))
        {
            asset = StaticMesh::Deserialize(meshBinaryPath);
            if (!asset)
            {
                return nullptr;
            }

            asset->handle = handle;
            asset->SetSourcePath(Asset::ReadSourcePathFromMetaFile(meshBinaryPath));
            prepareMeshGpuAndMaterials(asset);
            asset->CalculateLocalAABB();
            return asset;
        }

        // Load from .fbx/.gltf/.glb
        MeshImportOptions importOpts = payload.meshOptions;
        importOpts.importMaterials = payload.importMaterials;
        importOpts.importTextures = payload.importTextures;
        importOpts.combineMeshes = payload.combineMeshes;
        importOpts.generatePrefab = payload.generatePrefab;

        AssetWorker::ReportStatus("Parsing static mesh...", 0.18f);
        MeshScene<VertexMeshStatic> meshScene;
        MeshLoader::LoadSceneGraph(metadata.filepath.generic_string(), meshScene, assetManager, importOpts);

        std::error_code dirEc;
        if (!std::filesystem::exists(outputRootDirectory, dirEc))
            std::filesystem::create_directories(outputRootDirectory, dirEc);

        // Import textures and materials from the same parse used for geometry,
        // so material handles and mesh references stay consistent.
        if (payload.importMaterials)
        {
            AssetWorker::ReportStatus("Importing materials and textures...", 0.50f);
            LOG_INFO("[Asset Importer] Importing materials and textures for StaticMesh: {} materials to process", meshScene.materials.size());
            ImportMeshMaterialsAndTextures(meshScene, outputRootDirectory, materialBinExt, allowOverwrite, payload, assetManager, project.get(), reservedPaths);
        }

        AssetWorker::ReportStatus("Serializing static mesh...", 0.85f);

        asset = StaticMesh::Create();
        std::unordered_map<const StaticMeshInstance *, int> instanceToFlatIndex;
        for (size_t meshIdx = 0; meshIdx < meshScene.flatMeshes.size(); ++meshIdx)
        {
            Ref<StaticMeshInstance> m = meshScene.flatMeshes[meshIdx];

            if (payload.importMaterials && meshScene.materialMap.contains(static_cast<int>(meshIdx)))
            {
                const int matIdx = meshScene.materialMap[static_cast<int>(meshIdx)];
                if (matIdx >= 0 && matIdx < static_cast<int>(meshScene.materials.size()))
                {
                    Ref<Material> mat = meshScene.materials[matIdx];
                    m->SetMaterial(mat->handle);
                }
            }
            instanceToFlatIndex[m.get()] = static_cast<int>(asset->GetMeshInstances().size());
            asset->AddMeshInstance(m);
        }

        asset->handle = handle;
        asset->SetSourcePath(payload.trackSourceAsset ? resolveTrackedSourcePath(metadata.filepath) : std::filesystem::path{});

        const std::vector<OrderedMeshSceneNode> orderedNodes = CollectMeshBearingNodesPreOrder(meshScene);
        std::vector<MeshHierarchyNode> hierarchyNodes;
        hierarchyNodes.reserve(orderedNodes.size());
        for (const OrderedMeshSceneNode &ord : orderedNodes)
        {
            const MeshNode<VertexMeshStatic> &srcNode = meshScene.nodes[ord.originalNodeIdx];
            MeshHierarchyNode hNode;
            hNode.name = srcNode.name;
            hNode.parentIndex = ord.parentOrderedIdx;
            hNode.localTransform = srcNode.local;
            if (!srcNode.meshes.empty())
            {
                auto it = instanceToFlatIndex.find(srcNode.meshes[0].get());
                if (it != instanceToFlatIndex.end())
                    hNode.meshInstanceIndex = it->second;
            }
            hierarchyNodes.push_back(std::move(hNode));
        }
        asset->SetHierarchyNodes(hierarchyNodes);

        if (importOpts.generatePrefab && !importOpts.combineMeshes && !orderedNodes.empty())
        {
            const std::filesystem::path partsDir = outputRootDirectory / (cleanMeshStem + "_Parts");
            std::filesystem::create_directories(partsDir, dirEc);

            std::vector<PrefabMeshNodeBuildEntry> prefabEntries;
            prefabEntries.reserve(orderedNodes.size());

            for (size_t i = 0; i < orderedNodes.size(); ++i)
            {
                const OrderedMeshSceneNode &ord = orderedNodes[i];
                const MeshNode<VertexMeshStatic> &srcNode = meshScene.nodes[ord.originalNodeIdx];

                PrefabMeshNodeBuildEntry entry;
                entry.name = srcNode.name.empty() ? std::format("{}_Part_{}", cleanMeshStem, i) : srcNode.name;
                entry.parentIndex = ord.parentOrderedIdx;
                entry.localTransform = srcNode.local;
                entry.isSkeletal = false;

                if (!srcNode.meshes.empty())
                {
                    Ref<StaticMesh> partMesh = StaticMesh::Create();
                    partMesh->SetSourcePath(asset->GetSourcePath());

                    for (const auto &srcInst : srcNode.meshes)
                    {
                        if (!srcInst || !srcInst->GetPrimitive())
                            continue;

                        std::vector<VertexMeshStatic> partVerts = srcInst->GetPrimitive()->vertices;
                        if (importOpts.bakeNodeTransforms)
                        {
                            TransformVerticesByInverse(partVerts, srcNode.global);
                        }

                        auto partPrim = MeshPrimitive<VertexMeshStatic>::Create(partVerts, srcInst->GetPrimitive()->indices);
                        auto partInst = StaticMeshInstance::Create(srcInst->GetName(), partPrim);
                        partInst->SetMaterial(srcInst->GetMaterialAssetHandle());
                        partMesh->AddMeshInstance(partInst);
                    }

                    partMesh->CalculateLocalAABB();
                    if (importOpts.generateSurfaceCacheCards || importOpts.generateMeshSDF)
                    {
                        partMesh->BakeSurfaceCacheData(importOpts.meshSDFResolution);
                    }

                    const std::string partBaseName = SanitizeAssetName(entry.name, "Part");
                    const std::filesystem::path partPath = BuildUniqueAssetPath(
                        partsDir,
                        partBaseName,
                        staticMeshBinExt,
                        allowOverwrite ? nullptr : assetManager,
                        &reservedPaths,
                        !allowOverwrite);
                    const std::filesystem::path partRelPath = project->GetProjectFilepath(partPath);
                    AssetHandle partHandle = allowOverwrite ? assetManager->GetAssetHandle(partRelPath) : AssetHandle(0);
                    if (partHandle == AssetHandle(0))
                        partHandle = AssetHandle();

                    partMesh->handle = partHandle;
                    assetManager->SuppressWatchPath(partPath);
                    partMesh->Serialize(partPath);
                    assetManager->AssignMetaData(partHandle, { partRelPath, AssetType::StaticMesh });
                    assetManager->AssignAsset(partHandle, partMesh);

                    entry.meshHandle = partHandle;
                }

                prefabEntries.push_back(std::move(entry));
            }

            if (Ref<Prefab> generatedPrefab = Prefab::CreateFromMeshHierarchy(cleanMeshStem, prefabEntries, project.get()))
            {
                const auto prefabExt = GetAssetExtensionFromType(AssetType::Prefab);
                const std::filesystem::path prefabPath = BuildUniqueAssetPath(
                    outputRootDirectory,
                    cleanMeshStem,
                    prefabExt,
                    allowOverwrite ? nullptr : assetManager,
                    &reservedPaths,
                    !allowOverwrite);
                const std::filesystem::path prefabRelPath = project->GetProjectFilepath(prefabPath);

                AssetHandle generatedPrefabHandle = allowOverwrite ? assetManager->GetAssetHandle(prefabRelPath) : AssetHandle(0);
                if (generatedPrefabHandle == AssetHandle(0))
                    generatedPrefabHandle = AssetHandle();

                generatedPrefab->handle = generatedPrefabHandle;
                assetManager->SuppressWatchPath(prefabPath);
                generatedPrefab->Serialize(prefabPath);
                assetManager->AssignMetaData(generatedPrefabHandle, { prefabRelPath, AssetType::Prefab });
                assetManager->AssignAsset(generatedPrefabHandle, generatedPrefab);

                asset->SetPrefabHandle(generatedPrefabHandle);
                if (payload.outGeneratedPrefabHandle)
                    *payload.outGeneratedPrefabHandle = generatedPrefabHandle;
            }
        }

        {
            MeshLODSettings lodSettings = MeshLODSettings::Default();
            lodSettings.optimizeOnImport = importOpts.optimizeMesh;
            lodSettings.autoGenerateLODs = importOpts.generateLODs;
            lodSettings.lodCount = std::clamp(importOpts.lodCount, 1u, 8u);
            asset->SetLODSettings(lodSettings);
            if (importOpts.optimizeMesh)
            {
                asset->OptimizeMesh();
            }
            else if (importOpts.generateLODs && lodSettings.lodCount > 1)
            {
                asset->GenerateLODs(&lodSettings);
            }
        }

        prepareMeshGpuAndMaterials(asset);
        asset->CalculateLocalAABB();
        if (importOpts.generateSurfaceCacheCards || importOpts.generateMeshSDF)
        {
            asset->BakeSurfaceCacheData(importOpts.meshSDFResolution);
        }
        assetManager->SuppressWatchPath(meshBinaryPath);
        asset->Serialize(meshBinaryPath);
        asset->CalculateLocalAABB();

        const std::filesystem::path metaPath = Asset::GetMetaFilePath(meshBinaryPath);
        assetManager->SuppressWatchPath(metaPath);
        asset->SerializeMetaFile(metaPath, [&payload](Serializer &sr)
        {
            sr.AddKeyValue("ImportMaterials", payload.importMaterials);
        });

        if (Ref<Asset> existingAsset = assetManager->TryGetAsset(handle))
        {
            if (Ref<StaticMesh> existingMesh = existingAsset->As<StaticMesh>())
            {
                auto newInstances = asset->GetMeshInstances();
                const AssetHandle newPrefabHandle = asset->GetPrefabHandle();
                const auto newHierarchyNodes = asset->GetHierarchyNodes();
                const std::filesystem::path newSourcePath = asset->GetSourcePath();
                Application::SubmitToRenderThread([assetManager, existingMesh, newInstances = std::move(newInstances), newPrefabHandle, newHierarchyNodes, newSourcePath]() mutable
                {
                    auto oldInstances = std::make_shared<std::vector<Ref<StaticMeshInstance>>>(existingMesh->GetMeshInstances());
                    existingMesh->SetMeshInstances(newInstances);
                    existingMesh->SetHierarchyNodes(newHierarchyNodes);
                    if (newPrefabHandle != AssetHandle(0))
                        existingMesh->SetPrefabHandle(newPrefabHandle);
                    existingMesh->SetSourcePath(newSourcePath);
                    existingMesh->CalculateLocalAABB();
                    existingMesh->SetReadyFlag(true);
                    assetManager->DeferReleaseResource(std::move(oldInstances));
                }, "AssetImporter::UpdateStaticMesh");
                asset = existingMesh;
            }
            else
            {
                assetManager->AssignAsset(handle, asset);
            }
        }
        else
        {
            assetManager->AssignAsset(handle, asset);
        }

        assetManager->AssignMetaData(handle, { meshRelativePath, AssetType::StaticMesh });
        if (payload.trackSourceAsset)
            assetManager->TrackMeshSourceAsset(handle);
        else
            assetManager->UntrackMeshSourceAsset(handle);

        return asset;
    }

    Ref<Skeleton> AssetImporter::ImportSkeleton(AssetHandle handle, const AssetMetaData &metadata, AssetManager *assetManager)
    {
        Ref<Skeleton> asset = Skeleton::Deserialize(metadata.filepath);
        if (asset)
        {
            asset->handle = handle;
            asset->SetReadyFlag(true);
        }
        return asset;
    }

    Ref<SkeletalAnimation> AssetImporter::ImportSkeletalAnimation(AssetHandle handle, const AssetMetaData &metadata, AssetManager *assetManager)
    {
        Ref<SkeletalAnimation> asset;
        std::string ext = metadata.filepath.extension().string();
        std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
        if (ext == ".fbx")
        {
            MeshImportOptions opts{};
            opts.importAllAnimations = true;
            Ref<Skeleton> skel = CreateRef<Skeleton>();
            std::vector<Ref<SkeletalAnimation>> clips;
            FBXMeshLoader::LoadSkeletonOnly(metadata.filepath.string(), skel, assetManager, opts);
            FBXMeshLoader::LoadAnimationsOnly(metadata.filepath.string(), skel, clips, assetManager, opts);
            if (!clips.empty())
            {
                asset = clips[0];
            }
        }
        else
        {
            asset = SkeletalAnimation::Deserialize(metadata.filepath);
        }

        if (asset)
        {
            asset->handle = handle;
            asset->SetSkeletonHandle(asset->GetSkeletonHandle());
            asset->SetReadyFlag(true);
            asset->SetDirtyFlag(false);
        }
        return asset;
    }

    Ref<Animation2D> AssetImporter::ImportAnimation2D(AssetHandle handle, const AssetMetaData &metadata, AssetManager *assetManager)
    {
        if (!std::filesystem::exists(metadata.filepath))
        {
            LOG_ERROR("File does not exists {0}", metadata.filepath.generic_string());
            return nullptr;
        }

        Ref<Animation2D> asset = Animation2D::Deserialize(metadata.filepath);
        if (asset)
        {
            asset->handle = handle;
            asset->SetReadyFlag(true);
            asset->SetDirtyFlag(false);
        }
        return asset;
    }

    Ref<AnimatorController2D> AssetImporter::ImportAnimatorController2D(AssetHandle handle, const AssetMetaData &metadata, AssetManager *assetManager)
    {
        if (!std::filesystem::exists(metadata.filepath))
        {
            LOG_ERROR("File does not exists {0}", metadata.filepath.generic_string());
            return nullptr;
        }

        Ref<AnimatorController2D> asset = AnimatorController2D::Deserialize(metadata.filepath);
        if (asset)
        {
            asset->handle = handle;
            asset->SetReadyFlag(true);
            asset->SetDirtyFlag(false);
        }
        return asset;
    }

    Ref<AnimatorController> AssetImporter::ImportAnimatorController(AssetHandle handle, const AssetMetaData &metadata, AssetManager *assetManager)
    {
        if (!std::filesystem::exists(metadata.filepath))
        {
            LOG_ERROR("File does not exists {0}", metadata.filepath.generic_string());
            return nullptr;
        }

        Ref<AnimatorController> asset = AnimatorController::Deserialize(metadata.filepath);
        if (asset)
        {
            asset->handle = handle;
            asset->SetSkeletonHandle(asset->GetSkeletonHandle());
            asset->SetReadyFlag(true);
            asset->SetDirtyFlag(false);
        }
        return asset;
    }

    Ref<Material> AssetImporter::ImportMaterial(AssetHandle handle, const AssetMetaData &metadata, AssetManager *assetManager)
    {
        Ref<Material> asset = Material::Deserialize(metadata.filepath);
        if (asset)
        {
            asset->handle = handle;
            asset->SetReadyFlag(true);
        }
        return asset;
    }

    Ref<Material2D> AssetImporter::ImportMaterial2D(AssetHandle handle, const AssetMetaData &metadata, AssetManager *assetManager)
    {
        Ref<Material2D> asset = Material2D::Deserialize(metadata.filepath);
        if (asset)
        {
            asset->handle = handle;
            asset->SetReadyFlag(true);
        }
        return asset;
    }

    Ref<ScriptableObject> AssetImporter::ImportScriptableObject(AssetHandle handle, const AssetMetaData &metadata, AssetManager *assetManager)
    {
        if (!std::filesystem::exists(metadata.filepath))
        {
            LOG_ERROR("[AssetImporter] ScriptableObject file does not exist: {}", metadata.filepath.generic_string());
            return nullptr;
        }

        Ref<ScriptableObject> so = ScriptableObject::Deserialize(metadata.filepath);
        if (so)
        {
            so->handle = handle;
            so->SetReadyFlag(true);
            so->SetDirtyFlag(false);
        }
        return so;
    }

    Ref<lua::Script> AssetImporter::ImportLuaScript(AssetHandle handle, const AssetMetaData &metadata, AssetManager *assetManager)
    {
        if (!std::filesystem::exists(metadata.filepath))
        {
            LOG_ERROR("[AssetImporter] LuaScript file does not exist: {}", metadata.filepath.generic_string());
            return nullptr;
        }

        Ref<lua::Script> script = CreateRef<lua::Script>(metadata.filepath);
        if (script)
        {
            script->handle = handle;
            script->SetReadyFlag(true);
            script->SetDirtyFlag(false);
        }
        return script;
    }

    Ref<CSharpScript> AssetImporter::ImportCSharpScript(AssetHandle handle, const AssetMetaData &metadata, AssetManager *assetManager)
    {
        (void)assetManager;
        if (!std::filesystem::exists(metadata.filepath))
        {
            LOG_ERROR("[AssetImporter] CSharpScript file does not exist: {}", metadata.filepath.generic_string());
            return nullptr;
        }

        Ref<CSharpScript> script = CreateRef<CSharpScript>(metadata.filepath);
        if (script)
        {
            script->handle = handle;
            script->SetReadyFlag(true);
            script->SetDirtyFlag(false);
        }
        return script;
    }

    Ref<SoundCue> AssetImporter::ImportSoundCue(AssetHandle handle, const AssetMetaData &metadata, AssetManager *assetManager)
    {
        (void)assetManager;
        Ref<SoundCue> cue = SoundCue::Deserialize(metadata.filepath);
        if (cue)
        {
            cue->handle = handle;
            cue->SetReadyFlag(true);
            cue->SetDirtyFlag(false);
        }
        return cue;
    }

    Ref<InputAction> AssetImporter::ImportInputAction(AssetHandle handle, const AssetMetaData &metadata, AssetManager *assetManager)
    {
        (void)assetManager;
        Ref<InputAction> action = InputAction::Deserialize(metadata.filepath);
        if (action)
        {
            action->handle = handle;
            action->SetReadyFlag(true);
            action->SetDirtyFlag(false);
        }
        return action;
    }

    Ref<InputMappingContext> AssetImporter::ImportInputMappingContext(AssetHandle handle, const AssetMetaData &metadata, AssetManager *assetManager)
    {
        (void)assetManager;
        Ref<InputMappingContext> ctx = InputMappingContext::Deserialize(metadata.filepath);
        if (ctx)
        {
            ctx->handle = handle;
            ctx->SetReadyFlag(true);
            ctx->SetDirtyFlag(false);
        }
        return ctx;
    }

    Ref<VfxEffect> AssetImporter::ImportVfxEffect(AssetHandle handle, const AssetMetaData &metadata, AssetManager *assetManager)
    {
        (void)assetManager;
        Ref<VfxEffect> vfx = VfxEffect::CreateFromFile(metadata.filepath);
        if (vfx)
        {
            vfx->handle = handle;
            vfx->SetReadyFlag(true);
            vfx->SetDirtyFlag(false);
        }
        return vfx;
    }

    Ref<SurfaceAudioTable> AssetImporter::ImportSurfaceAudioTable(AssetHandle handle, const AssetMetaData &metadata, AssetManager *assetManager)
    {
        (void)assetManager;
        Ref<SurfaceAudioTable> table = SurfaceAudioTable::CreateFromFile(metadata.filepath);
        if (table)
        {
            table->handle = handle;
            table->SetReadyFlag(true);
            table->SetDirtyFlag(false);
        }
        return table;
    }

    Ref<Scene> AssetImporter::ImportScene(AssetHandle handle, const AssetMetaData &metadata, AssetManager *assetManager)
    {
        Ref<Scene> scene;
        if (auto project = assetManager->LockActiveProject())
        {
            scene = SceneSerializer::Deserialize(metadata.filepath, project.get());
        }

        if (scene)
        {
            scene->handle = handle;
            scene->SetReadyFlag(true);
        }
        return scene;
    }

    Ref<WorldAsset> AssetImporter::ImportWorld(AssetHandle handle, const AssetMetaData &metadata, AssetManager *)
    {
        Ref<WorldAsset> world = WorldAsset::Deserialize(metadata.filepath);
        if (world)
        {
            world->handle = handle;
            world->SetReadyFlag(true);
        }
        return world;
    }

    Ref<Texture> AssetImporter::ImportTexture(AssetHandle handle, const AssetMetaData &metadata, AssetManager *assetManager)
    {
        TextureCreateInfo createInfo;
        const std::string extension = texture_utils::ToLowerCopy(metadata.filepath.extension().string());
        const bool isIxTex = (extension == ".ixtex") || IsIgniteBinaryFile(metadata.filepath);
        const bool isHDR = extension == ".hdr" || extension == ".exr";
        const bool isDDS = extension == ".dds";

        createInfo.format = (isIxTex || isDDS) ? nri::Format::UNKNOWN : (isHDR ? nri::Format::RGBA32_SFLOAT : nri::Format::RGBA8_UNORM);
        createInfo.mipLevels = (isIxTex || isDDS) ? 0 : (isHDR ? 1 : 4);
        createInfo.flip = isIxTex ? false : isHDR;
        createInfo.initialLayout = nri::Layout::SHADER_RESOURCE;
        createInfo.keepInitialState = true; // should keep initial state
        createInfo.deferGpuCreate = true;

        return ImportTexture(handle, metadata, createInfo, assetManager);
    }

    Ref<Texture> AssetImporter::ImportTexture(AssetHandle handle, const AssetMetaData &metadata, const TextureCreateInfo &createInfo, AssetManager *assetManager)
    {
        TextureCreateInfo importCreateInfo = createInfo;
        const bool isIxTex = (texture_utils::ToLowerCopy(metadata.filepath.extension().string()) == ".ixtex")
            || IsIgniteBinaryFile(metadata.filepath);
        const bool isDDS = texture_utils::IsDdsFile(metadata.filepath);

        if (!isIxTex && !isDDS && importCreateInfo.format == nri::Format::UNKNOWN)
        {
            importCreateInfo.format = nri::Format::RGBA8_UNORM;
        }

        if (!isIxTex && !isDDS && importCreateInfo.mipLevels == 0)
        {
            importCreateInfo.mipLevels = 1;
        }

        if (importCreateInfo.initialLayout == nri::Layout::UNDEFINED)
        {
            importCreateInfo.initialLayout = nri::Layout::SHADER_RESOURCE;
        }

        // Load texture pixel data on worker thread (no GPU operations)
        Ref<Texture> result = Texture::Create(metadata.filepath, importCreateInfo, nullptr);
        if (!result)
        {
            return nullptr;
        }

        result->handle = handle;
        if (!isIxTex)
        {
            result->PrepareUploadData(4);
        }

        Texture::SubmitAsyncUpload(result, [texture = result]()
        {
            texture->NotifyChange();
        });

        return result;
    }

    Ref<FmodSound> AssetImporter::ImportAudio(AssetHandle handle, const AssetMetaData &metadata, AssetManager *assetManager)
    {
        Ref<FmodSound> sound = FmodSound::Create(metadata.filepath.filename().string(), metadata.filepath.generic_string(), FMOD_DEFAULT);
        if (sound)
        {
            sound->handle = handle;
            sound->SetReadyFlag(true);
            sound->SetDirtyFlag(false);
        }
        return sound;
    }

    Ref<Prefab> AssetImporter::ImportPrefab(AssetHandle handle, const AssetMetaData &metadata, AssetManager *assetManager)
    {
        Ref<Project> project = assetManager ? assetManager->LockActiveProject() : nullptr;
        Ref<Prefab> prefab = Prefab::Deserialize(metadata.filepath, project.get());
        if (prefab)
        {
            prefab->handle = handle;
            prefab->SetReadyFlag(true);
        }
        return prefab;
    }

    Ref<TerrainData> AssetImporter::ImportTerrain(AssetHandle handle, const AssetMetaData &metadata, AssetManager *assetManager)
    {
        Ref<TerrainData> terrain = TerrainData::Deserialize(metadata.filepath);
        if (terrain)
        {
            terrain->handle = handle;
            terrain->SetReadyFlag(true);
        }
        return terrain;
    }
}
