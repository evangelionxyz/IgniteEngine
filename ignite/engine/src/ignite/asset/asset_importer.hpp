// Copyright (c) 2026 Evangelion Manuhutu

#pragma once
#ifndef IGN_ASSET_IMPORTER_HPP
#define IGN_ASSET_IMPORTER_HPP

#include "ignite/asset/asset.hpp"
#include "ignite/scene/component.hpp"

#include <functional>
#include <memory>
#include <mutex>
#include <unordered_map>
#include <unordered_set>

namespace ignite
{
    struct TextureCreateInfo;
    struct FmodSound;
    class SoundCue;
    class InputAction;
    class InputMappingContext;
    class VfxEffect;
    class SurfaceAudioTable;
    class Environment;
    class Mesh;
    class Skeleton;
    class Material2D;
    class SpriteSheet;
    class Animation2D;
    class AssetManager;
    class GraphicsPipeline;
    class SkeletalAnimation;
    class AnimationMontage;
    class BlendSpace;
    class LocomotionController;
    class AnimatorController;
    class AnimatorController2D;
    class Scene;
    class WorldAsset;
    class Prefab;
    class Font;
    class WidgetCanvas;
    class ScriptableObject;
    class CSharpScript;

    namespace lua
    {
        class Script;
    }

    enum class FileStatus : uint8_t
    {
        Failure = 0,
        Success = 1,
        Pending = 2,

        Unknown,
    };

    enum class ImportType : uint8_t
    {
        None = 0,
        Open,
        Save,
        Import,
    };

    struct FileImportPayload
    {
        ImportType type = ImportType::None;
        FileStatus status = FileStatus::Unknown;
        AssetMetaData metadata;
        std::filesystem::path targetDirectory;
        void *userData = nullptr;
    };

    enum class ImportCollisionPolicy : uint8_t
    {
        ReuseExisting = 0,
        CreateSeparate = 1,
    };

    struct BatchImportSession
    {
        std::mutex mutex;
        // Key: lowercase "<normalizedDir>|<cleanName><ext>"
        std::unordered_map<std::string, AssetHandle> textureHandles;
        std::unordered_map<std::string, AssetHandle> materialHandles;
        // Keys already claimed/created during this batch session
        std::unordered_set<std::string> claimedKeys;
        // Shared across concurrent worker threads in the same batch session
        std::unordered_set<std::string> reservedLowerPaths;
    };

    struct StaticMeshImportPayload : public FileImportPayload
    {
		bool importMaterials = true;
		bool importTextures = true;
		bool combineMeshes = false;
		bool generatePrefab = true;
		bool forceRebuild = false;
        bool overwriteExisting = false;
        bool trackSourceAsset = false;
        ImportCollisionPolicy batchMaterialCollision = ImportCollisionPolicy::ReuseExisting;
        ImportCollisionPolicy existingMaterialCollision = ImportCollisionPolicy::CreateSeparate;
        std::shared_ptr<BatchImportSession> batchSession;
        std::filesystem::path outputMeshPath;
        MeshImportOptions meshOptions;
        AssetHandle *outGeneratedPrefabHandle = nullptr;
        std::vector<AssetHandle> *outUpdatedMaterials = nullptr;
        std::vector<AssetHandle> *outUpdatedTextures = nullptr;
    };

	struct SkeletalMeshImportPayload : public StaticMeshImportPayload
    {
        bool importMesh = true;
        bool importSkeleton = true;
        bool importAnimations = true;
        bool useExistingSkeletonForAnimations = false;

        AssetHandle existingSkeletonHandle = AssetHandle(0);
    };

    class IGN_API AssetImporter
    {
    public:
        static Ref<Asset> Import(AssetHandle handle, const AssetMetaData &metadata, AssetManager *assetManager);
        static void ImportAsync(AssetHandle handle, const AssetMetaData &metadata, AssetManager *assetManager, std::function<void(Ref<Asset>, AssetHandle)> callback);

		static Ref<SkeletalMesh> ImportSkeletalMesh(AssetHandle handle, const AssetMetaData &metadata, AssetManager *assetManager, const SkeletalMeshImportPayload &payload = SkeletalMeshImportPayload());
		static Ref<StaticMesh> ImportStaticMesh(AssetHandle handle, const AssetMetaData &metadata, AssetManager *assetManager, const StaticMeshImportPayload &payload = StaticMeshImportPayload());

        static Ref<Material> ImportMaterial(AssetHandle handle, const AssetMetaData &metadata, AssetManager *assetManager);
        static Ref<Material2D> ImportMaterial2D(AssetHandle handle, const AssetMetaData &metadata, AssetManager *assetManager);
        static Ref<SpriteSheet> ImportSpriteSheet(AssetHandle handle, const AssetMetaData &metadata, AssetManager *assetManager);
        static Ref<Font> ImportFont(AssetHandle handle, const AssetMetaData &metadata, AssetManager *assetManager);
        static Ref<WidgetCanvas> ImportWidget(AssetHandle handle, const AssetMetaData &metadata, AssetManager *assetManager);
        static Ref<WidgetCanvas> ImportRmlDocument(AssetHandle handle, const AssetMetaData &metadata, AssetManager *assetManager);
        static Ref<Asset> ImportRmlStyleSheet(AssetHandle handle, const AssetMetaData &metadata, AssetManager *assetManager);
        static Ref<Skeleton> ImportSkeleton(AssetHandle handle, const AssetMetaData &metadata, AssetManager *assetManager);
        static Ref<SkeletalAnimation> ImportSkeletalAnimation(AssetHandle handle, const AssetMetaData &metadata, AssetManager *assetManager);
        static Ref<AnimationMontage> ImportAnimationMontage(AssetHandle handle, const AssetMetaData &metadata, AssetManager *assetManager);
        static Ref<BlendSpace> ImportBlendSpace(AssetHandle handle, const AssetMetaData &metadata, AssetManager *assetManager);
        static Ref<LocomotionController> ImportLocomotionController(AssetHandle handle, const AssetMetaData &metadata, AssetManager *assetManager);
        static Ref<AnimatorController> ImportAnimatorController(AssetHandle handle, const AssetMetaData &metadata, AssetManager *assetManager);

        static Ref<Animation2D> ImportAnimation2D(AssetHandle handle, const AssetMetaData &metadata, AssetManager *assetManager);
        static Ref<AnimatorController2D> ImportAnimatorController2D(AssetHandle handle, const AssetMetaData &metadata, AssetManager *assetManager);

        static Ref<ScriptableObject> ImportScriptableObject(AssetHandle handle, const AssetMetaData &metadata, AssetManager *assetManager);
        static Ref<lua::Script> ImportLuaScript(AssetHandle handle, const AssetMetaData &metadata, AssetManager *assetManager);
        static Ref<CSharpScript> ImportCSharpScript(AssetHandle handle, const AssetMetaData &metadata, AssetManager *assetManager);
        static Ref<Prefab> ImportPrefab(AssetHandle handle, const AssetMetaData &metadata, AssetManager *assetManager);
        static Ref<Scene> ImportScene(AssetHandle handle, const AssetMetaData &metadata, AssetManager *assetManager);
        static Ref<WorldAsset> ImportWorld(AssetHandle handle, const AssetMetaData &metadata, AssetManager *assetManager);
        static Ref<Texture> ImportTexture(AssetHandle handle, const AssetMetaData &metadata, AssetManager *assetManager);
        static Ref<Texture> ImportTexture(AssetHandle handle, const AssetMetaData &metadata, const TextureCreateInfo &createInfo, AssetManager *assetManager);
        static Ref<FmodSound> ImportAudio(AssetHandle handle, const AssetMetaData &metadata, AssetManager *assetManager);
        static Ref<SoundCue> ImportSoundCue(AssetHandle handle, const AssetMetaData &metadata, AssetManager *assetManager);
        static Ref<InputAction> ImportInputAction(AssetHandle handle, const AssetMetaData &metadata, AssetManager *assetManager);
        static Ref<InputMappingContext> ImportInputMappingContext(AssetHandle handle, const AssetMetaData &metadata, AssetManager *assetManager);
        static Ref<VfxEffect> ImportVfxEffect(AssetHandle handle, const AssetMetaData &metadata, AssetManager *assetManager);
        static Ref<SurfaceAudioTable> ImportSurfaceAudioTable(AssetHandle handle, const AssetMetaData &metadata, AssetManager *assetManager);
        static Ref<TerrainData> ImportTerrain(AssetHandle handle, const AssetMetaData &metadata, AssetManager *assetManager);

        static std::string SanitizeAssetName(const std::string &name, const std::string &fallback = "Asset");
        static std::filesystem::path BuildUniqueAssetPath(
            const std::filesystem::path &directory,
            const std::string &baseName,
            const std::string &extension,
            AssetManager *assetManager = nullptr,
            std::unordered_set<std::string> *reservedLowerPaths = nullptr,
            bool checkExisting = true);
    };
}

#endif
