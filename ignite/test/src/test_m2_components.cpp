// Copyright (c) 2026 Evangelion Manuhutu

#include <gtest/gtest.h>

#include "ignite/project/project.hpp"
#include "ignite/scene/component.hpp"
#include "ignite/scene/entity.hpp"
#include "ignite/scene/scene.hpp"
#include "ignite/scene/scene_manager.hpp"
#include "ignite/serializer/scene_serializer.hpp"

#include <nlohmann/json.hpp>
#include <filesystem>
#include <string>

namespace
{
    std::filesystem::path MakeTempDir(const char *tag)
    {
        auto dir = std::filesystem::temp_directory_path() / tag;
        std::error_code ec;
        std::filesystem::remove_all(dir, ec);
        std::filesystem::create_directories(dir, ec);
        return dir;
    }
}

TEST(M2ComponentTests, EntityTypeWorldEnvironmentDoesNotCollideWithAudio)
{
    EXPECT_NE(static_cast<uint16_t>(ignite::EntityType_Audio),
              static_cast<uint16_t>(ignite::EntityType_WorldEnvironment));
    EXPECT_EQ((ignite::EntityType_Audio & ignite::EntityType_WorldEnvironment),
              static_cast<ignite::EntityType>(0));

    const std::string flags = ignite::EntityTypeFlagsToString(
        ignite::EntityType_Audio | ignite::EntityType_WorldEnvironment);
    EXPECT_NE(flags.find("Audio"), std::string::npos);
    EXPECT_NE(flags.find("WorldEnvironment"), std::string::npos);

    const ignite::EntityType parsed = ignite::EntityTypeFromStringFlags(flags);
    EXPECT_NE((parsed & ignite::EntityType_Audio), static_cast<ignite::EntityType>(0));
    EXPECT_NE((parsed & ignite::EntityType_WorldEnvironment), static_cast<ignite::EntityType>(0));
}

TEST(M2ComponentTests, ComponentTypeToStringCoversPreviouslyMissingTypes)
{
    EXPECT_STREQ(ignite::ComponentTypeToString(ignite::CompType_WorldEnvironment), "CompType_WorldEnvironment");
    EXPECT_STREQ(ignite::ComponentTypeToString(ignite::CompType_Animator2D), "CompType_Animator2D");
    EXPECT_STREQ(ignite::ComponentTypeToString(ignite::CompType_HeightFieldCollider), "CompType_HeightFieldCollider");
    EXPECT_STREQ(ignite::ComponentTypeToString(ignite::CompType_NetworkIdentity), "CompType_NetworkIdentity");
    EXPECT_STREQ(ignite::ComponentTypeToString(ignite::CompType_Arrow), "CompType_Arrow");
    EXPECT_STREQ(ignite::ComponentTypeToString(ignite::CompType_Decal), "CompType_Decal");
    EXPECT_STREQ(ignite::ComponentTypeToString(ignite::CompType_Vehicle), "CompType_Vehicle");
}

TEST(M2ComponentTests, SceneSerializerRoundTripsM2Components)
{
    const auto tempDir = MakeTempDir("ignite_m2_comp_roundtrip");
    Ref<ignite::Project> project = ignite::Project::New("M2TestProj", tempDir);
    ASSERT_NE(project, nullptr);

    Ref<ignite::Scene> scene = ignite::Scene::Create(project.get());
    ASSERT_NE(scene, nullptr);

    const ignite::UUID entityId(424242ULL);
    ignite::Entity e = ignite::SceneManager::CreateEntity(scene.get(), "FullEntity", ignite::EntityType_Node, entityId);
    e.AddComponent<ignite::TransformComponent>();

    auto &arrow = e.AddComponent<ignite::ArrowComponent>();
    arrow.color = glm::vec4(0.1f, 0.8f, 0.2f, 1.0f);
    arrow.length = 3.25f;
    arrow.headSize = 0.45f;
    arrow.editorOnly = false;

    auto &decal = e.AddComponent<ignite::DecalComponent>();
    decal.albedoTexture = ignite::AssetHandle(111);
    decal.normalTexture = ignite::AssetHandle(222);
    decal.roughnessTexture = ignite::AssetHandle(333);
    decal.boxExtents = glm::vec3(2.0f, 1.5f, 3.0f);
    decal.opacity = 0.7f;
    decal.sortPriority = 5;
    decal.visible = true;

    auto &vehicle = e.AddComponent<ignite::VehicleComponent>();
    vehicle.enabled = true;
    vehicle.desc = ignite::physics::VehicleDesc::DefaultFourWheel();
    vehicle.desc.maxEngineTorque = 780.0f;
    vehicle.desc.differentialRatio = 4.1f;

    auto &audio = e.AddComponent<ignite::AudioSourceComponent>();
    audio.rolloffMode = ignite::AudioSourceComponent::AudioRolloffMode::LinearSquare;
    audio.mixerBus = "Music";
    audio.enableOcclusion = true;
    audio.occlusionStrength = 0.85f;
    audio.occlusionSmoothSpeed = 12.0f;

    auto &gi = e.AddComponent<ignite::IrradianceVolumeComponent>();
    gi.dynamicRelight = true;
    gi.relightProbesPerFrame = 8;
    gi.relightHysteresis = 0.88f;

    auto &rag = e.AddComponent<ignite::RagdollComponent>();
    rag.active = true;
    rag.totalMass = 82.0f;
    ignite::RagdollBoneConfig bc;
    bc.jointIndex = 3;
    bc.jointName = "Spine";
    bc.useCapsule = true;
    bc.capsuleRadius = 0.12f;
    bc.capsuleHalfHeight = 0.25f;
    bc.mass = 18.0f;
    bc.swingConeDeg = 35.0f;
    rag.boneConfigs.push_back(bc);

    auto &plane = e.AddComponent<ignite::PlaneColliderComponent>();
    plane.center = glm::vec3(1.0f, 2.0f, 3.0f);
    plane.scale = glm::vec3(4.0f, 5.0f, 6.0f);

    auto &cam = e.AddComponent<ignite::CameraComponent>();
    cam.camera.postProcessing.colorGrading.lutTextureHandle = 9999ULL;
    cam.camera.postProcessing.colorGrading.lutIntensity = 0.6f;

    const auto sceneFile = tempDir / "m2_test.ixscene";
    ignite::SceneSerializer saver(scene, project.get());
    ASSERT_TRUE(saver.Serialize(sceneFile));

    Ref<ignite::Scene> loaded = ignite::SceneSerializer::Deserialize(sceneFile, project.get());
    ASSERT_NE(loaded, nullptr);

    ignite::Entity le = ignite::SceneManager::GetEntity(loaded.get(), entityId);
    ASSERT_TRUE(le.IsValid());

    ASSERT_TRUE(le.HasComponent<ignite::ArrowComponent>());
    EXPECT_FLOAT_EQ(le.GetComponent<ignite::ArrowComponent>().length, 3.25f);
    EXPECT_FLOAT_EQ(le.GetComponent<ignite::ArrowComponent>().headSize, 0.45f);
    EXPECT_FALSE(le.GetComponent<ignite::ArrowComponent>().editorOnly);

    ASSERT_TRUE(le.HasComponent<ignite::DecalComponent>());
    EXPECT_EQ(static_cast<uint64_t>(le.GetComponent<ignite::DecalComponent>().albedoTexture), 111ULL);
    EXPECT_EQ(le.GetComponent<ignite::DecalComponent>().sortPriority, 5);
    EXPECT_FLOAT_EQ(le.GetComponent<ignite::DecalComponent>().opacity, 0.7f);

    ASSERT_TRUE(le.HasComponent<ignite::VehicleComponent>());
    EXPECT_FLOAT_EQ(le.GetComponent<ignite::VehicleComponent>().desc.maxEngineTorque, 780.0f);
    EXPECT_EQ(le.GetComponent<ignite::VehicleComponent>().desc.wheels.size(), 4u);

    ASSERT_TRUE(le.HasComponent<ignite::AudioSourceComponent>());
    EXPECT_EQ(le.GetComponent<ignite::AudioSourceComponent>().rolloffMode,
              ignite::AudioSourceComponent::AudioRolloffMode::LinearSquare);
    EXPECT_EQ(le.GetComponent<ignite::AudioSourceComponent>().mixerBus, "Music");
    EXPECT_TRUE(le.GetComponent<ignite::AudioSourceComponent>().enableOcclusion);
    EXPECT_FLOAT_EQ(le.GetComponent<ignite::AudioSourceComponent>().occlusionSmoothSpeed, 12.0f);

    ASSERT_TRUE(le.HasComponent<ignite::IrradianceVolumeComponent>());
    EXPECT_TRUE(le.GetComponent<ignite::IrradianceVolumeComponent>().dynamicRelight);
    EXPECT_EQ(le.GetComponent<ignite::IrradianceVolumeComponent>().relightProbesPerFrame, 8u);
    EXPECT_FLOAT_EQ(le.GetComponent<ignite::IrradianceVolumeComponent>().relightHysteresis, 0.88f);

    ASSERT_TRUE(le.HasComponent<ignite::RagdollComponent>());
    ASSERT_EQ(le.GetComponent<ignite::RagdollComponent>().boneConfigs.size(), 1u);
    EXPECT_EQ(le.GetComponent<ignite::RagdollComponent>().boneConfigs[0].jointName, "Spine");
    EXPECT_TRUE(le.GetComponent<ignite::RagdollComponent>().boneConfigs[0].useCapsule);

    ASSERT_TRUE(le.HasComponent<ignite::PlaneColliderComponent>());
    EXPECT_FLOAT_EQ(le.GetComponent<ignite::PlaneColliderComponent>().center.y, 2.0f);

    ASSERT_TRUE(le.HasComponent<ignite::CameraComponent>());
    EXPECT_EQ(le.GetComponent<ignite::CameraComponent>().camera.postProcessing.colorGrading.lutTextureHandle, 9999ULL);
    EXPECT_FLOAT_EQ(le.GetComponent<ignite::CameraComponent>().camera.postProcessing.colorGrading.lutIntensity, 0.6f);

    // Hierarchy JSON must expose previously missing components.
    const std::string hierarchyStr = ignite::SceneSerializer::GetSceneHierarchyJson(loaded.get());
    const auto hierarchyJson = nlohmann::json::parse(hierarchyStr);
    ASSERT_TRUE(hierarchyJson.is_array());
    ASSERT_EQ(hierarchyJson.size(), 1u);
    const auto &comps = hierarchyJson[0]["components"];
    auto hasCompType = [&](const char *name)
    {
        for (const auto &c : comps)
        {
            if (c.contains("type") && c["type"] == name)
                return true;
        }
        return false;
    };
    EXPECT_TRUE(hasCompType("Arrow"));
    EXPECT_TRUE(hasCompType("Decal"));
    EXPECT_TRUE(hasCompType("Vehicle"));
    EXPECT_TRUE(hasCompType("Ragdoll"));
    EXPECT_TRUE(hasCompType("IrradianceVolume"));

    loaded.reset();
    scene.reset();
    ignite::Project::CloseActive();
    project.reset();
    std::error_code ec;
    std::filesystem::remove_all(tempDir, ec);
}
