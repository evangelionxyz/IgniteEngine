// Copyright (c) 2026 Evangelion Manuhutu

#include <gtest/gtest.h>

#include "ignite/animation/animator/animator_controller.hpp"
#include "ignite/animation/blend_space.hpp"
#include "ignite/animation/skeletal_animation.hpp"
#include "ignite/asset/asset.hpp"
#include "ignite/asset/asset_manager.hpp"
#include "ignite/core/vfs/vfs.hpp"
#include "ignite/graphics/objects/material.hpp"
#include "ignite/graphics/objects/mesh.hpp"
#include "ignite/project/project.hpp"
#include "ignite/scene/component.hpp"
#include "ignite/scene/entity.hpp"
#include "ignite/scene/scene.hpp"

#include <atomic>
#include <filesystem>
#include <unordered_set>
#include <vector>

using namespace ignite;

namespace
{
    class TrackedAsset : public Asset
    {
    public:
        TrackedAsset(std::atomic<int> *destroyedCounter = nullptr, AssetType type = AssetType::Texture)
            : m_DestroyedCounter(destroyedCounter), m_Type(type)
        {
        }

        ~TrackedAsset() override
        {
            if (m_DestroyedCounter)
                m_DestroyedCounter->fetch_add(1, std::memory_order_relaxed);
        }

        void CollectDependencies(std::vector<AssetHandle> &outDeps) const override
        {
            for (AssetHandle dep : dependencies)
            {
                if (dep != AssetHandle(0))
                    outDeps.push_back(dep);
            }
        }

        AssetType GetAssetType() override { return m_Type; }

        std::vector<AssetHandle> dependencies;

    private:
        std::atomic<int> *m_DestroyedCounter = nullptr;
        AssetType m_Type = AssetType::Texture;
    };

    class AssetGCTest : public ::testing::Test
    {
    protected:
        void SetUp() override
        {
            m_AM = AssetManager::GetInstance();
            ASSERT_NE(m_AM, nullptr);
            m_OriginalConfig = m_AM->GetGCConfig();
            m_AM->FlushDeferredReleases();
            m_AM->ResumeUnloadAssets();
            m_Project = CreateProject("AssetGCTest_" + std::to_string(++s_Counter));
            ASSERT_NE(m_Project, nullptr);
        }

        void TearDown() override
        {
            if (m_AM)
            {
                for (AssetManager::GCRootProviderToken tok : m_RootTokens)
                    m_AM->UnregisterGCRootProvider(tok);
                m_RootTokens.clear();

                m_AM->SetGCConfig(m_OriginalConfig);
                m_AM->ResumeUnloadAssets();
                if (m_Project)
                    m_Project->SetActiveScene(nullptr);
                m_AM->FlushDeferredReleases();
                m_AM->Reset();
            }

            m_Project.reset();
            Project::CloseActive();

            if (!m_ProjectDir.empty())
            {
                std::error_code ec;
                std::filesystem::remove_all(m_ProjectDir, ec);
            }
        }

        Ref<Project> CreateProject(const std::string &name)
        {
            const std::filesystem::path root = vfs::GetExecutableDirectory() / "test-resources";
            m_ProjectDir = root / "temp" / name;

            std::error_code ec;
            if (std::filesystem::exists(m_ProjectDir, ec))
                std::filesystem::remove_all(m_ProjectDir, ec);
            std::filesystem::create_directories(m_ProjectDir, ec);

            ProjectInfo info{};
            info.name = name;
            info.filepath = m_ProjectDir / (name + ".ixproj");
            info.rootDirectory = m_ProjectDir;
            info.assetDirectory = "Assets";
            info.scriptsDirectory = "Scripts";
            info.assetRegistryFilepath = "AssetRegistry.ixreg";
            info.configuration = ProjectConfiguration::Debug;

            Ref<Project> project = Project::Create(info);
            if (project)
                m_AM->SetActiveProject(project);
            return project;
        }

        AssetHandle RegisterAndAssign(const Ref<Asset> &asset, AssetType type, const std::string &relPath)
        {
            AssetHandle h = AssetHandle();
            asset->handle = h;
            asset->SetReadyFlag(true);
            AssetMetaData meta{};
            meta.type = type;
            meta.filepath = relPath;
            m_AM->AssignMetaData(h, meta);
            m_AM->AssignAsset(h, asset);
            return h;
        }

        AssetManager *m_AM = nullptr;
        AssetGCConfig m_OriginalConfig{};
        Ref<Project> m_Project;
        std::filesystem::path m_ProjectDir;
        std::vector<AssetManager::GCRootProviderToken> m_RootTokens;
        static inline int s_Counter = 0;
    };
}

TEST_F(AssetGCTest, AssetRecordSingleOwnership)
{
    AssetHandle h = AssetHandle();
    {
        Ref<TrackedAsset> asset = CreateRef<TrackedAsset>();
        asset->handle = h;
        AssetMetaData meta{};
        meta.type = AssetType::Texture;
        meta.filepath = "Assets/SingleOwner.png";
        m_AM->AssignMetaData(h, meta);
        m_AM->AssignAsset(h, asset);
    }

    const auto &loaded = m_AM->GetLoadedAssets();
    auto it = loaded.find(h);
    ASSERT_NE(it, loaded.end());
    EXPECT_EQ(it->second.use_count(), 1);
}

TEST_F(AssetGCTest, TransitiveMarkAndSweep)
{
    AssetHandle sceneHandle = AssetHandle();
    AssetHandle meshHandle = AssetHandle();
    AssetHandle matHandle = AssetHandle();
    AssetHandle texHandle = AssetHandle();
    AssetHandle orphanHandle = AssetHandle();

    {
        Ref<Texture> dummyTex;
        Ref<TrackedAsset> tex = CreateRef<TrackedAsset>(nullptr, AssetType::Texture);
        tex->handle = texHandle;
        AssetMetaData texMeta{ "Assets/Used.png", AssetType::Texture };
        m_AM->AssignMetaData(texHandle, texMeta);
        m_AM->AssignAsset(texHandle, tex);

        Ref<Material> mat = CreateRef<Material>();
        mat->handle = matHandle;
        mat->baseColorTextureHandle = texHandle;
        AssetMetaData matMeta{ "Assets/Used.ixmat", AssetType::Material };
        m_AM->AssignMetaData(matHandle, matMeta);
        m_AM->AssignAsset(matHandle, mat);

        Ref<StaticMesh> mesh = StaticMesh::Create();
        mesh->handle = meshHandle;
        Ref<StaticMeshInstance> inst = StaticMeshInstance::Create("Part", Ref<MeshPrimitive<VertexMeshStatic>>{});
        inst->SetMaterial(matHandle);
        mesh->AddMeshInstance(inst);
        AssetMetaData meshMeta{ "Assets/Used.mesh", AssetType::StaticMesh };
        m_AM->AssignMetaData(meshHandle, meshMeta);
        m_AM->AssignAsset(meshHandle, mesh);

        Ref<Scene> scene = Scene::Create(m_Project.get());
        scene->handle = sceneHandle;
        auto e = scene->registry->create();
        StaticMeshComponent smc{};
        smc.handle = meshHandle;
        scene->registry->emplace<StaticMeshComponent>(e, smc);
        m_Project->SetActiveScene(scene);

        Ref<TrackedAsset> orphan = CreateRef<TrackedAsset>(nullptr, AssetType::Texture);
        orphan->handle = orphanHandle;
        AssetMetaData orphanMeta{ "Assets/Orphan.png", AssetType::Texture };
        m_AM->AssignMetaData(orphanHandle, orphanMeta);
        m_AM->AssignAsset(orphanHandle, orphan);
    }

    AssetGCConfig cfg = m_AM->GetGCConfig();
    cfg.tickIntervalSeconds = 0.0f;
    m_AM->SetGCConfig(cfg);

    const AssetGCStats stats = m_AM->CollectGarbage(AssetGCMode::HardPurge);
    EXPECT_EQ(stats.evictedCount, 1u);
    EXPECT_TRUE(m_AM->IsAssetLoaded(meshHandle));
    EXPECT_TRUE(m_AM->IsAssetLoaded(matHandle));
    EXPECT_TRUE(m_AM->IsAssetLoaded(texHandle));
    EXPECT_FALSE(m_AM->IsAssetLoaded(orphanHandle));
}

TEST_F(AssetGCTest, SceneTransitionHardPurge)
{
    AssetHandle meshHandle = AssetHandle();
    AssetHandle matHandle = AssetHandle();
    AssetHandle texHandle = AssetHandle();

    {
        Ref<TrackedAsset> tex = CreateRef<TrackedAsset>(nullptr, AssetType::Texture);
        tex->handle = texHandle;
        m_AM->AssignMetaData(texHandle, { "Assets/HeavyTex.png", AssetType::Texture });
        m_AM->AssignAsset(texHandle, tex);

        Ref<Material> mat = CreateRef<Material>();
        mat->handle = matHandle;
        mat->baseColorTextureHandle = texHandle;
        m_AM->AssignMetaData(matHandle, { "Assets/HeavyMat.ixmat", AssetType::Material });
        m_AM->AssignAsset(matHandle, mat);

        Ref<StaticMesh> mesh = StaticMesh::Create();
        mesh->handle = meshHandle;
        Ref<StaticMeshInstance> inst = StaticMeshInstance::Create("HeavyPart", Ref<MeshPrimitive<VertexMeshStatic>>{});
        inst->SetMaterial(matHandle);
        mesh->AddMeshInstance(inst);
        m_AM->AssignMetaData(meshHandle, { "Assets/Heavy.mesh", AssetType::StaticMesh });
        m_AM->AssignAsset(meshHandle, mesh);

        Ref<Scene> heavyScene = Scene::Create(m_Project.get());
        heavyScene->handle = AssetHandle();
        auto e = heavyScene->registry->create();
        StaticMeshComponent smc{};
        smc.handle = meshHandle;
        heavyScene->registry->emplace<StaticMeshComponent>(e, smc);
        m_Project->SetActiveScene(heavyScene);
    }

    AssetGCConfig cfg = m_AM->GetGCConfig();
    cfg.tickIntervalSeconds = 0.0f;
    m_AM->SetGCConfig(cfg);

    // Everything should stay live while HeavyScene is active
    EXPECT_EQ(m_AM->CollectGarbage(AssetGCMode::HardPurge).evictedCount, 0u);

    // Switch to EmptyScene
    {
        Ref<Scene> emptyScene = Scene::Create(m_Project.get());
        emptyScene->handle = AssetHandle();
        m_Project->SetActiveScene(emptyScene);
    }

    // All three (mesh, material, texture) must be evicted in a SINGLE HardPurge pass
    const AssetGCStats stats = m_AM->CollectGarbage(AssetGCMode::HardPurge);
    EXPECT_EQ(stats.evictedCount, 3u);
    EXPECT_FALSE(m_AM->IsAssetLoaded(meshHandle));
    EXPECT_FALSE(m_AM->IsAssetLoaded(matHandle));
    EXPECT_FALSE(m_AM->IsAssetLoaded(texHandle));
}

TEST_F(AssetGCTest, SoftGCGracePeriod)
{
    AssetGCConfig cfg{};
    cfg.tickIntervalSeconds = 5.0f;
    cfg.gracePeriodSeconds = 15.0f;
    cfg.gpuFramesToWait = 4;
    cfg.maxReleasesPerFrame = 8;
    m_AM->SetGCConfig(cfg);

    AssetHandle h = RegisterAndAssign(CreateRef<TrackedAsset>(), AssetType::Texture, "Assets/Grace.png");

    // 5s elapsed (< 15s)
    m_AM->CollectGarbage(AssetGCMode::Soft);
    EXPECT_TRUE(m_AM->IsAssetLoaded(h));

    // 10s elapsed (< 15s)
    m_AM->CollectGarbage(AssetGCMode::Soft);
    EXPECT_TRUE(m_AM->IsAssetLoaded(h));

    // 15s elapsed (>= 15s) -> evicted
    const AssetGCStats stats = m_AM->CollectGarbage(AssetGCMode::Soft);
    EXPECT_EQ(stats.evictedCount, 1u);
    EXPECT_FALSE(m_AM->IsAssetLoaded(h));
}

TEST_F(AssetGCTest, PinnedAndRootProviderProtection)
{
    AssetGCConfig cfg = m_AM->GetGCConfig();
    cfg.tickIntervalSeconds = 0.0f;
    m_AM->SetGCConfig(cfg);

    AssetHandle pinnedHandle = RegisterAndAssign(CreateRef<TrackedAsset>(), AssetType::Texture, "Assets/Pinned.png");
    AssetHandle rootedHandle = RegisterAndAssign(CreateRef<TrackedAsset>(), AssetType::Texture, "Assets/Rooted.png");
    AssetHandle unpinnedHandle = RegisterAndAssign(CreateRef<TrackedAsset>(), AssetType::Texture, "Assets/Unpinned.png");

    m_AM->PinAsset(pinnedHandle);
    AssetManager::GCRootProviderToken token = m_AM->RegisterGCRootProvider(
        [rootedHandle](std::unordered_set<AssetHandle> &outRoots)
        {
            outRoots.insert(rootedHandle);
        });
    m_RootTokens.push_back(token);

    const AssetGCStats first = m_AM->CollectGarbage(AssetGCMode::HardPurge);
    EXPECT_EQ(first.evictedCount, 1u);
    EXPECT_TRUE(m_AM->IsAssetLoaded(pinnedHandle));
    EXPECT_TRUE(m_AM->IsAssetLoaded(rootedHandle));
    EXPECT_FALSE(m_AM->IsAssetLoaded(unpinnedHandle));

    m_AM->UnpinAsset(pinnedHandle);
    m_AM->UnregisterGCRootProvider(token);
    m_RootTokens.clear();

    const AssetGCStats second = m_AM->CollectGarbage(AssetGCMode::HardPurge);
    EXPECT_EQ(second.evictedCount, 2u);
    EXPECT_FALSE(m_AM->IsAssetLoaded(pinnedHandle));
    EXPECT_FALSE(m_AM->IsAssetLoaded(rootedHandle));
}

TEST_F(AssetGCTest, AmortizedDeferredRelease)
{
    AssetGCConfig cfg{};
    cfg.tickIntervalSeconds = 0.0f; // disable periodic soft GC during frame stepping
    cfg.gpuFramesToWait = 4;
    cfg.maxReleasesPerFrame = 5;
    m_AM->SetGCConfig(cfg);

    std::atomic<int> destroyedCount{ 0 };
    constexpr int kTotalAssets = 20;
    for (int i = 0; i < kTotalAssets; ++i)
    {
        Ref<TrackedAsset> asset = CreateRef<TrackedAsset>(&destroyedCount, AssetType::Texture);
        RegisterAndAssign(asset, AssetType::Texture, "Assets/Deferred_" + std::to_string(i) + ".png");
    }

    const AssetGCStats stats = m_AM->CollectGarbage(AssetGCMode::HardPurge);
    EXPECT_EQ(stats.evictedCount, static_cast<size_t>(kTotalAssets));
    EXPECT_EQ(stats.deferredPendingCount, static_cast<size_t>(kTotalAssets));
    EXPECT_EQ(destroyedCount.load(), 0);

    // Frames 1-3: countdown 4->3->2->1, 0 destructors run
    for (int frame = 1; frame <= 3; ++frame)
    {
        m_AM->OnUpdate(0.016f);
        EXPECT_EQ(destroyedCount.load(), 0) << "Unexpected destruction on frame " << frame;
    }

    // Frame 4: countdown 1->0, 5 destructors run
    m_AM->OnUpdate(0.016f);
    EXPECT_EQ(destroyedCount.load(), 5);

    // Frame 5: 5 more destructors run
    m_AM->OnUpdate(0.016f);
    EXPECT_EQ(destroyedCount.load(), 10);

    // Frame 6: 5 more destructors run
    m_AM->OnUpdate(0.016f);
    EXPECT_EQ(destroyedCount.load(), 15);

    // Frame 7: final 5 destructors run
    m_AM->OnUpdate(0.016f);
    EXPECT_EQ(destroyedCount.load(), 20);
}

TEST_F(AssetGCTest, FlushDeferredReleases)
{
    AssetGCConfig cfg{};
    cfg.tickIntervalSeconds = 0.0f;
    cfg.gpuFramesToWait = 10;
    cfg.maxReleasesPerFrame = 1;
    m_AM->SetGCConfig(cfg);

    std::atomic<int> destroyedCount{ 0 };
    for (int i = 0; i < 6; ++i)
    {
        Ref<TrackedAsset> asset = CreateRef<TrackedAsset>(&destroyedCount, AssetType::Texture);
        RegisterAndAssign(asset, AssetType::Texture, "Assets/Flush_" + std::to_string(i) + ".png");
    }

    EXPECT_EQ(m_AM->CollectGarbage(AssetGCMode::HardPurge).evictedCount, 6u);
    EXPECT_EQ(destroyedCount.load(), 0);

    m_AM->FlushDeferredReleases();
    EXPECT_EQ(destroyedCount.load(), 6);
}

TEST_F(AssetGCTest, CachedStartupSceneEvictedInSinglePass)
{
    AssetHandle sponzaHandle = AssetHandle();
    AssetHandle emptySceneHandle = AssetHandle();
    AssetHandle meshHandle = AssetHandle();
    AssetHandle matHandle = AssetHandle();
    AssetHandle texHandle = AssetHandle();
    AssetHandle currentSceneHandle = sponzaHandle;

    AssetManager::GCRootProviderToken token = m_AM->RegisterGCRootProvider(
        [&currentSceneHandle](std::unordered_set<AssetHandle> &outRoots)
        {
            if (currentSceneHandle != AssetHandle(0))
                outRoots.insert(currentSceneHandle);
        });
    m_RootTokens.push_back(token);

    {
        Ref<TrackedAsset> tex = CreateRef<TrackedAsset>(nullptr, AssetType::Texture);
        tex->handle = texHandle;
        m_AM->AssignMetaData(texHandle, { "Assets/SponzaTex.png", AssetType::Texture });
        m_AM->AssignAsset(texHandle, tex);

        Ref<Material> mat = CreateRef<Material>();
        mat->handle = matHandle;
        mat->baseColorTextureHandle = texHandle;
        m_AM->AssignMetaData(matHandle, { "Assets/SponzaMat.ixmat", AssetType::Material });
        m_AM->AssignAsset(matHandle, mat);

        Ref<StaticMesh> mesh = StaticMesh::Create();
        mesh->handle = meshHandle;
        Ref<StaticMeshInstance> inst = StaticMeshInstance::Create("SponzaPart", Ref<MeshPrimitive<VertexMeshStatic>>{});
        inst->SetMaterial(matHandle);
        mesh->AddMeshInstance(inst);
        m_AM->AssignMetaData(meshHandle, { "Assets/Sponza.mesh", AssetType::StaticMesh });
        m_AM->AssignAsset(meshHandle, mesh);

        // Simulate OnOpenProjectWithScene: startup scene is cached in AssetManager
        Ref<Scene> startupScene = Scene::Create(m_Project.get());
        startupScene->handle = sponzaHandle;
        auto e = startupScene->registry->create();
        StaticMeshComponent smc{};
        smc.handle = meshHandle;
        startupScene->registry->emplace<StaticMeshComponent>(e, smc);

        m_AM->AssignMetaData(sponzaHandle, { "Assets/Sponza.ixscene", AssetType::Scene });
        m_AM->AssignAsset(sponzaHandle, startupScene);
        startupScene->PreloadReferencedAssets();
        m_Project->SetActiveScene(startupScene);
    }

    AssetGCConfig cfg = m_AM->GetGCConfig();
    cfg.tickIntervalSeconds = 0.0f;
    m_AM->SetGCConfig(cfg);

    // While Sponza is current, nothing is evicted
    EXPECT_EQ(m_AM->CollectGarbage(AssetGCMode::HardPurge).evictedCount, 0u);

    // Switch to EmptyScene and update currentSceneHandle BEFORE HardPurge (matching fixed SceneOpen)
    {
        Ref<Scene> emptyScene = Scene::Create(m_Project.get());
        emptyScene->handle = emptySceneHandle;
        m_Project->SetActiveScene(emptyScene);
        currentSceneHandle = emptySceneHandle;
    }

    // All 4 (startup scene + mesh + material + texture) must be evicted in a SINGLE HardPurge pass
    const AssetGCStats stats = m_AM->CollectGarbage(AssetGCMode::HardPurge);
    EXPECT_EQ(stats.evictedCount, 4u);
    EXPECT_FALSE(m_AM->IsAssetLoaded(sponzaHandle));
    EXPECT_FALSE(m_AM->IsAssetLoaded(meshHandle));
    EXPECT_FALSE(m_AM->IsAssetLoaded(matHandle));
    EXPECT_FALSE(m_AM->IsAssetLoaded(texHandle));
}

TEST_F(AssetGCTest, BlendSpaceAndAnimationDependenciesKeptLive)
{
    AssetHandle meshHandle = AssetHandle();
    AssetHandle ctrlHandle = AssetHandle();
    AssetHandle blendSpaceHandle = AssetHandle();
    AssetHandle animHandle = AssetHandle();

    {
        Ref<SkeletalAnimation> anim = CreateRef<SkeletalAnimation>();
        anim->handle = animHandle;
        m_AM->AssignMetaData(animHandle, { "Assets/Characters/pistol_idle.ixanim", AssetType::SkeletalAnimation });
        m_AM->AssignAsset(animHandle, anim);

        Ref<BlendSpace> bs = BlendSpace::Create();
        bs->handle = blendSpaceHandle;
        BlendSpaceSample sample{};
        sample.SetAnimationHandle(animHandle);
        bs->samples.push_back(sample);
        m_AM->AssignMetaData(blendSpaceHandle, { "Assets/Characters/locomotion.bsp", AssetType::BlendSpace });
        m_AM->AssignAsset(blendSpaceHandle, bs);

        Ref<AnimatorController> ctrl = AnimatorController::Create();
        ctrl->handle = ctrlHandle;
        AnimState state{};
        state.name = "Idle";
        state.SetBlendSpaceHandle(blendSpaceHandle);
        ctrl->states[state.name] = state;
        m_AM->AssignMetaData(ctrlHandle, { "Assets/Characters/bot.ixanimctrl", AssetType::AnimatorController });
        m_AM->AssignAsset(ctrlHandle, ctrl);

        Ref<SkeletalMesh> mesh = SkeletalMesh::Create();
        mesh->handle = meshHandle;
        mesh->SetAnimator(ctrlHandle);
        m_AM->AssignMetaData(meshHandle, { "Assets/Characters/bot.skmesh", AssetType::SkeletalMesh });
        m_AM->AssignAsset(meshHandle, mesh);

        Ref<Scene> scene = Scene::Create(m_Project.get());
        scene->handle = AssetHandle();
        auto e = scene->registry->create();
        SkeletalMeshComponent skc{};
        skc.handle = meshHandle;
        scene->registry->emplace<SkeletalMeshComponent>(e, skc);
        m_Project->SetActiveScene(scene);
    }

    AssetGCConfig cfg = m_AM->GetGCConfig();
    cfg.tickIntervalSeconds = 5.0f;
    cfg.gracePeriodSeconds = 10.0f;
    m_AM->SetGCConfig(cfg);

    // Run Soft GC well past gracePeriodSeconds — nothing in the BlendSpace chain may be evicted
    for (int i = 0; i < 4; ++i)
    {
        EXPECT_EQ(m_AM->CollectGarbage(AssetGCMode::Soft).evictedCount, 0u);
    }

    // HardPurge must also preserve the entire chain
    EXPECT_EQ(m_AM->CollectGarbage(AssetGCMode::HardPurge).evictedCount, 0u);
    EXPECT_TRUE(m_AM->IsAssetLoaded(meshHandle));
    EXPECT_TRUE(m_AM->IsAssetLoaded(ctrlHandle));
    EXPECT_TRUE(m_AM->IsAssetLoaded(blendSpaceHandle));
    EXPECT_TRUE(m_AM->IsAssetLoaded(animHandle));
}

TEST_F(AssetGCTest, ProjectCloseReleasesAllResources)
{
    AssetGCConfig cfg{};
    cfg.tickIntervalSeconds = 0.0f;
    cfg.gpuFramesToWait = 10;
    cfg.maxReleasesPerFrame = 1;
    m_AM->SetGCConfig(cfg);

    std::atomic<int> destroyedCount{ 0 };
    constexpr int kActiveCount = 3;
    constexpr int kPinnedCount = 2;
    constexpr int kDeferredCount = 4;
    constexpr int kTotalCount = kActiveCount + kPinnedCount + kDeferredCount;

    {
        Ref<Scene> scene = Scene::Create(m_Project.get());
        scene->handle = AssetHandle();

        for (int i = 0; i < kActiveCount; ++i)
        {
            AssetHandle h = RegisterAndAssign(
                CreateRef<TrackedAsset>(&destroyedCount, AssetType::Texture),
                AssetType::Texture,
                "Assets/CloseActive_" + std::to_string(i) + ".png");
            auto e = scene->registry->create();
            Sprite2DComponent sp{};
            sp.handle = h;
            scene->registry->emplace<Sprite2DComponent>(e, sp);
        }

        for (int i = 0; i < kPinnedCount; ++i)
        {
            AssetHandle h = RegisterAndAssign(
                CreateRef<TrackedAsset>(&destroyedCount, AssetType::Texture),
                AssetType::Texture,
                "Assets/ClosePinned_" + std::to_string(i) + ".png");
            m_AM->PinAsset(h);
        }

        for (int i = 0; i < kDeferredCount; ++i)
        {
            RegisterAndAssign(
                CreateRef<TrackedAsset>(&destroyedCount, AssetType::Texture),
                AssetType::Texture,
                "Assets/CloseDeferred_" + std::to_string(i) + ".png");
        }

        m_Project->SetActiveScene(scene);

        // Push the kDeferredCount unreferenced assets into m_DeferredReleases (10 frames wait)
        const AssetGCStats preClose = m_AM->CollectGarbage(AssetGCMode::HardPurge);
        EXPECT_EQ(preClose.evictedCount, static_cast<size_t>(kDeferredCount));
        EXPECT_EQ(destroyedCount.load(), 0);
    }

    // Close the project — must release active, pinned, AND deferred assets immediately
    m_Project->SetActiveScene(nullptr);
    Project::SetActive(m_Project);
    m_Project.reset();
    Project::CloseActive();

    EXPECT_EQ(destroyedCount.load(), kTotalCount);
    EXPECT_EQ(m_AM->GetLoadedAssetCount(), 0u);
    EXPECT_EQ(m_AM->GetAssetRegistryCount(), 0u);
    EXPECT_EQ(m_AM->GetLastGCStats().deferredPendingCount, 0u);

    // Verify AssetManager is cleanly reusable for a second project
    m_Project = CreateProject("AssetGCTest_Reopen_" + std::to_string(++s_Counter));
    ASSERT_NE(m_Project, nullptr);
    std::atomic<int> newProjectDestroyed{ 0 };
    AssetHandle newHandle = RegisterAndAssign(
        CreateRef<TrackedAsset>(&newProjectDestroyed, AssetType::Texture),
        AssetType::Texture,
        "Assets/NewProjectTex.png");
    EXPECT_TRUE(m_AM->IsAssetLoaded(newHandle));
    EXPECT_EQ(newProjectDestroyed.load(), 0);
}

TEST_F(AssetGCTest, PurgeUnusedAssetsImmediateBreaksParentChildRefChainInSinglePass)
{
    AssetGCConfig cfg = m_AM->GetGCConfig();
    cfg.tickIntervalSeconds = 0.0f;
    cfg.gpuFramesToWait = 10;
    cfg.maxReleasesPerFrame = 1;
    m_AM->SetGCConfig(cfg);

    class ParentRefAsset : public Asset
    {
    public:
        explicit ParentRefAsset(Ref<Asset> childAsset, std::atomic<int> *counter)
            : child(std::move(childAsset)), destroyedCounter(counter)
        {
        }

        ~ParentRefAsset() override
        {
            if (destroyedCounter)
                destroyedCounter->fetch_add(1, std::memory_order_relaxed);
        }

        void CollectDependencies(std::vector<AssetHandle> &outDeps) const override
        {
            if (child && child->handle != AssetHandle(0))
                outDeps.push_back(child->handle);
        }

        AssetType GetAssetType() override { return AssetType::Scene; }

        Ref<Asset> child;
        std::atomic<int> *destroyedCounter = nullptr;
    };

    std::atomic<int> destroyedCount{ 0 };
    std::weak_ptr<Asset> weakParent;
    std::weak_ptr<Asset> weakChild;

    {
        Ref<TrackedAsset> child = CreateRef<TrackedAsset>(&destroyedCount, AssetType::Texture);
        AssetHandle childHandle = RegisterAndAssign(child, AssetType::Texture, "Assets/ChainChild.png");
        weakChild = child;

        Ref<ParentRefAsset> parent = CreateRef<ParentRefAsset>(child, &destroyedCount);
        RegisterAndAssign(parent, AssetType::Scene, "Assets/ChainParent.ixscene");
        weakParent = parent;
        (void)childHandle;
    }

    const AssetGCStats stats = m_AM->PurgeUnusedAssetsImmediate();
    EXPECT_EQ(stats.evictedCount, 2u);
    EXPECT_EQ(stats.deferredPendingCount, 0u);
    EXPECT_EQ(m_AM->GetLoadedAssetCount(), 0u);
    EXPECT_EQ(destroyedCount.load(), 2);
    EXPECT_TRUE(weakParent.expired());
    EXPECT_TRUE(weakChild.expired());
}

TEST_F(AssetGCTest, RegistryRevisionBumpsOnAssignEvictAndUnload)
{
    AssetGCConfig cfg = m_AM->GetGCConfig();
    cfg.tickIntervalSeconds = 0.0f;
    m_AM->SetGCConfig(cfg);

    const uint64_t rev0 = m_AM->GetAssetRegistryRevision();

    AssetHandle h1 = RegisterAndAssign(CreateRef<TrackedAsset>(), AssetType::Texture, "Assets/RevTest1.png");
    const uint64_t revAssign1 = m_AM->GetAssetRegistryRevision();
    EXPECT_GT(revAssign1, rev0);

    AssetHandle h2 = RegisterAndAssign(CreateRef<TrackedAsset>(), AssetType::Texture, "Assets/RevTest2.png");
    const uint64_t revAssign2 = m_AM->GetAssetRegistryRevision();
    EXPECT_GT(revAssign2, revAssign1);

    m_AM->UnloadAsset(h1);
    const uint64_t revUnload = m_AM->GetAssetRegistryRevision();
    EXPECT_GT(revUnload, revAssign2);
    EXPECT_FALSE(m_AM->IsAssetLoaded(h1));
    EXPECT_TRUE(m_AM->IsAssetLoaded(h2));

    const AssetGCStats gcStats = m_AM->CollectGarbage(AssetGCMode::HardPurge);
    EXPECT_EQ(gcStats.evictedCount, 1u);
    const uint64_t revEvict = m_AM->GetAssetRegistryRevision();
    EXPECT_GT(revEvict, revUnload);
    EXPECT_FALSE(m_AM->IsAssetLoaded(h2));
}
