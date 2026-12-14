// Copyright (c) 2026 Evangelion Manuhutu

#include <gtest/gtest.h>

#include "ignite/audio/fmod_audio.hpp"
#include "ignite/core/vfs/vfs.hpp"
#include "ignite/project/project.hpp"
#include "ignite/scene/component.hpp"
#include "ignite/scene/entity.hpp"
#include "ignite/scene/entity_snapshot.hpp"
#include "ignite/scene/scene.hpp"
#include "ignite/scene/scene_manager.hpp"
#include "ignite/serializer/scene_serializer.hpp"

#include <glm/gtc/quaternion.hpp>
#include <cmath>
#include <filesystem>

namespace
{
    class ScopedFmodAudio
    {
    public:
        ScopedFmodAudio()
        {
            if (!ignite::FmodAudio::GetFmodSystem())
            {
                m_Layer = std::make_unique<ignite::FmodAudio>();
                m_Layer->Init();
                m_OwnsAudio = (ignite::FmodAudio::GetFmodSystem() != nullptr);
            }
        }

        ~ScopedFmodAudio()
        {
            if (m_OwnsAudio && m_Layer)
            {
                m_Layer->Shutdown();
            }
        }

    private:
        std::unique_ptr<ignite::FmodAudio> m_Layer;
        bool m_OwnsAudio = false;
    };
}

TEST(AudioListenerTest, ListenerAttributesAndVelocity)
{
    ScopedFmodAudio fmodGuard;
    if (!ignite::FmodAudio::GetFmodSystem())
    {
        GTEST_SKIP() << "FMOD system unavailable in headless test environment";
    }

    Ref<ignite::Scene> scene = ignite::Scene::Create(nullptr);
    ASSERT_NE(scene, nullptr);

    ignite::Entity listener = ignite::SceneManager::CreateEmptyEntity(scene.get(), "Listener");
    ASSERT_TRUE(listener.IsValid());

    auto &tr = listener.GetComponent<ignite::TransformComponent>();
    tr.local.translation = glm::vec3(10.0f, 2.0f, -5.0f);
    tr.local.rotation = glm::angleAxis(glm::half_pi<float>(), glm::vec3(0.0f, 1.0f, 0.0f));
    tr.local.scale = glm::vec3(2.0f, 0.5f, 3.0f);

    auto &al = listener.AddComponent<ignite::AudioListenerComponent>();
    al.enabled = true;
    al.primary = true;
    al.dopplerScale = 1.5f;
    al.distanceFactor = 1.0f;
    al.rolloffScale = 1.2f;

    scene->UpdateTransforms(0.0f);
    scene->UpdateAudio(0.0f);

    const glm::vec3 pos0 = ignite::FmodAudio::GetListenerPosition();
    const glm::vec3 vel0 = ignite::FmodAudio::GetListenerVelocity();
    const glm::vec3 fwd0 = ignite::FmodAudio::GetListenerForward();
    const glm::vec3 up0 = ignite::FmodAudio::GetListenerUp();

    EXPECT_NEAR(pos0.x, 10.0f, 1e-3f);
    EXPECT_NEAR(pos0.y, 2.0f, 1e-3f);
    EXPECT_NEAR(pos0.z, -5.0f, 1e-3f);
    EXPECT_NEAR(glm::length(vel0), 0.0f, 1e-4f);
    EXPECT_NEAR(glm::length(fwd0), 1.0f, 1e-3f);
    EXPECT_NEAR(glm::length(up0), 1.0f, 1e-3f);
    EXPECT_NEAR(glm::dot(fwd0, up0), 0.0f, 1e-3f);

    // Move +2 units on X over 0.1s => velocity = (20, 0, 0)
    tr.local.translation = glm::vec3(12.0f, 2.0f, -5.0f);
    scene->UpdateTransforms(0.1f);
    scene->UpdateAudio(0.1f);

    const glm::vec3 vel1 = ignite::FmodAudio::GetListenerVelocity();
    EXPECT_NEAR(vel1.x, 20.0f, 1e-2f);
    EXPECT_NEAR(vel1.y, 0.0f, 1e-2f);
    EXPECT_NEAR(vel1.z, 0.0f, 1e-2f);
}

TEST(AudioListenerTest, PrimaryListenerSelection)
{
    ScopedFmodAudio fmodGuard;
    if (!ignite::FmodAudio::GetFmodSystem())
    {
        GTEST_SKIP() << "FMOD system unavailable in headless test environment";
    }

    Ref<ignite::Scene> scene = ignite::Scene::Create(nullptr);
    ASSERT_NE(scene, nullptr);

    ignite::Entity secondary = ignite::SceneManager::CreateEmptyEntity(scene.get(), "SecondaryListener");
    secondary.GetComponent<ignite::TransformComponent>().local.translation = glm::vec3(1.0f, 0.0f, 0.0f);
    auto &secAl = secondary.AddComponent<ignite::AudioListenerComponent>();
    secAl.enabled = true;
    secAl.primary = false;

    ignite::Entity primary = ignite::SceneManager::CreateEmptyEntity(scene.get(), "PrimaryListener");
    primary.GetComponent<ignite::TransformComponent>().local.translation = glm::vec3(99.0f, 0.0f, 0.0f);
    auto &priAl = primary.AddComponent<ignite::AudioListenerComponent>();
    priAl.enabled = true;
    priAl.primary = true;

    scene->UpdateTransforms(0.0f);
    EXPECT_EQ(scene->GetPrimaryAudioListener().GetUUID(), primary.GetUUID());

    scene->UpdateAudio(0.0f);
    EXPECT_NEAR(ignite::FmodAudio::GetListenerPosition().x, 99.0f, 1e-3f);

    // Disabling primary falls back to enabled secondary listener
    priAl.enabled = false;
    EXPECT_EQ(scene->GetPrimaryAudioListener().GetUUID(), secondary.GetUUID());
    scene->UpdateAudio(0.0f);
    EXPECT_NEAR(ignite::FmodAudio::GetListenerPosition().x, 1.0f, 1e-3f);
}

TEST(AudioListenerTest, SerializationAndSnapshotRoundtrip)
{
    Ref<ignite::Scene> srcScene = ignite::Scene::Create(nullptr);
    ASSERT_NE(srcScene, nullptr);

    ignite::Entity ent = ignite::SceneManager::CreateEmptyEntity(srcScene.get(), "AudioEntity");
    const ignite::UUID entId = ent.GetUUID();

    auto &al = ent.AddComponent<ignite::AudioListenerComponent>();
    al.enabled = false;
    al.primary = false;
    al.dopplerScale = 2.25f;
    al.distanceFactor = 0.5f;
    al.rolloffScale = 1.75f;

    auto &as = ent.AddComponent<ignite::AudioSourceComponent>();
    as.spatial = true;
    as.minDistance = 3.5f;
    as.maxDistance = 120.0f;

    // Snapshot roundtrip: capture, mutate, then restore into the scene.
    ignite::EntitySnapshot snap = ignite::SnapshotEntity(srcScene.get(), ent);
    ASSERT_TRUE(snap.audioListener.has_value());

    Ref<ignite::Scene> dstScene = ignite::Scene::Create(nullptr);
    ASSERT_NE(dstScene, nullptr);
    ignite::Entity restored = ignite::RestoreEntity(dstScene.get(), snap);
    ASSERT_TRUE(restored.IsValid());
    ASSERT_TRUE(restored.HasComponent<ignite::AudioListenerComponent>());
    ASSERT_TRUE(restored.HasComponent<ignite::AudioSourceComponent>());

    const auto &rAl = restored.GetComponent<ignite::AudioListenerComponent>();
    EXPECT_FALSE(rAl.enabled);
    EXPECT_FALSE(rAl.primary);
    EXPECT_FLOAT_EQ(rAl.dopplerScale, 2.25f);
    EXPECT_FLOAT_EQ(rAl.distanceFactor, 0.5f);
    EXPECT_FLOAT_EQ(rAl.rolloffScale, 1.75f);

    const auto &rAs = restored.GetComponent<ignite::AudioSourceComponent>();
    EXPECT_TRUE(rAs.spatial);
    EXPECT_FLOAT_EQ(rAs.minDistance, 3.5f);
    EXPECT_FLOAT_EQ(rAs.maxDistance, 120.0f);

    // SceneSerializer file roundtrip
    const std::filesystem::path tempDir = ignite::vfs::GetExecutableDirectory() / "test-resources" / "temp" / "audio_listener_ser";
    std::error_code ec;
    std::filesystem::remove_all(tempDir, ec);
    std::filesystem::create_directories(tempDir, ec);

    ignite::ProjectInfo projInfo{};
    projInfo.name = "AudioListenerTestProj";
    projInfo.rootDirectory = tempDir;
    projInfo.filepath = tempDir / "AudioListenerTestProj.ixproj";
    projInfo.assetDirectory = "Assets";
    projInfo.scriptsDirectory = "Scripts";
    projInfo.assetRegistryFilepath = "AssetRegistry.ixreg";
    projInfo.configuration = ignite::ProjectConfiguration::Debug;
    Ref<ignite::Project> project = ignite::Project::Create(projInfo);
    ASSERT_NE(project, nullptr);

    const std::filesystem::path sceneFile = tempDir / "audio_listener_roundtrip.ixscene";

    ignite::SceneSerializer serializer(srcScene, project.get());
    ASSERT_TRUE(serializer.Serialize(sceneFile));

    Ref<ignite::Scene> loadedScene = ignite::SceneSerializer::Deserialize(sceneFile, project.get());
    ASSERT_NE(loadedScene, nullptr);

    ignite::Entity loaded = ignite::SceneManager::GetEntity(loadedScene.get(), entId);
    ASSERT_TRUE(loaded.IsValid());
    ASSERT_TRUE(loaded.HasComponent<ignite::AudioListenerComponent>());
    ASSERT_TRUE(loaded.HasComponent<ignite::AudioSourceComponent>());

    const auto &loadedAl = loaded.GetComponent<ignite::AudioListenerComponent>();
    EXPECT_FALSE(loadedAl.enabled);
    EXPECT_FALSE(loadedAl.primary);
    EXPECT_FLOAT_EQ(loadedAl.dopplerScale, 2.25f);
    EXPECT_FLOAT_EQ(loadedAl.distanceFactor, 0.5f);
    EXPECT_FLOAT_EQ(loadedAl.rolloffScale, 1.75f);

    const auto &loadedAs = loaded.GetComponent<ignite::AudioSourceComponent>();
    EXPECT_TRUE(loadedAs.spatial);
    EXPECT_FLOAT_EQ(loadedAs.minDistance, 3.5f);
    EXPECT_FLOAT_EQ(loadedAs.maxDistance, 120.0f);

    loadedScene.reset();
    dstScene.reset();
    srcScene.reset();
    project.reset();
    ignite::Project::CloseActive();
    std::filesystem::remove_all(tempDir, ec);
}