// Copyright (c) 2026 Evangelion Manuhutu

#ifndef IGN_PREFAB_HPP
#define IGN_PREFAB_HPP

#include "ignite/asset/asset.hpp"
#include "ignite/scene/scene.hpp"
#include "ignite/scene/entity.hpp"

namespace ignite
{
    class Project;

    struct IGN_API PrefabMeshNodeBuildEntry
    {
        std::string name;
        int parentIndex = -1;
        glm::mat4 localTransform = glm::mat4(1.0f);
        AssetHandle meshHandle = AssetHandle(0);
        bool isSkeletal = false;
    };

    class IGN_API Prefab final : public Asset
    {
    public:
        Prefab() = default;
        explicit Prefab(Project *project);
        ~Prefab() override = default;

        Ref<Scene> GetPrefabScene() const { return m_PrefabScene; }
        UUID GetRootEntityUUID() const { return m_RootEntityUUID; }
        void SetRootEntityUUID(UUID uuid) { m_RootEntityUUID = uuid; }

        bool Serialize(const std::filesystem::path &filepath) override;
        static Ref<Prefab> Deserialize(const std::filesystem::path &filepath, Project *project);

        static Ref<Prefab> CreateFromEntity(Entity entity, Scene *scene, Project *project);
        static Ref<Prefab> CreateFromMeshHierarchy(const std::string &rootName, const std::vector<PrefabMeshNodeBuildEntry> &entries, Project *project);
        static void StripPrefabComponentsRecursive(Entity entity, Scene *scene);
        bool UpdateFromEntity(Entity entity, Scene *scene, Project *project);
        static Entity Instantiate(const Ref<Prefab> &prefab, Scene *targetScene);

        static AssetType GetStaticType() { return AssetType::Prefab; }
        AssetType GetAssetType() override { return GetStaticType(); }
        void CollectDependencies(std::vector<AssetHandle> &outDeps) const override;

    private:
        Ref<Scene> m_PrefabScene;
        UUID m_RootEntityUUID = UUID(0);
    };
}

#endif
