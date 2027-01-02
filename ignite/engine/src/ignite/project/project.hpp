// Copyright (c) 2026 Evangelion Manuhutu

#pragma once
#ifndef IGN_PROJECT_HPP
#define IGN_PROJECT_HPP

#include "ignite/core/base.hpp"
#include "ignite/asset/asset.hpp"
#include "ignite/asset/asset_manager.hpp"
#include "ignite/asset/material_manager.hpp"
#include "ignite/core/profiler/profiler.hpp"
#include "ignite/ai/nav_mesh.hpp"
#include "ignite/physics/2d/physics_2d.hpp"
#include "ignite/physics/3d/physics_3d.hpp"

#include <atomic>
#include <string>
#include <mutex>

#include "FileWatch.hpp"

namespace ignite
{
    class Scene;
    class ScriptEngine;

    enum class ProjectConfiguration
    {
        Debug = 0,
        Release,
        Shipping
    };

    enum class ProjectOpenMode
    {
        Editor = 0,
        Runtime = 1
    };

    struct ServerSettings
    {
        uint16_t port = 8192;
        uint16_t tickRate = 60;
        uint16_t snapshotRate = 20;
        uint32_t maxClients = 32;
        double handshakeTimeoutSec = 5.0;
        double chatMinIntervalSec = 0.25;
        bool autoStart = false;
        std::string defaultScene;

        bool operator==(const ServerSettings &other) const = default;
    };

    struct EditorSettings
    {
        uint32_t undoHistoryLimit = 200;
        bool recordSelectionUndo = true;

        bool operator==(const EditorSettings &other) const = default;
    };

    struct ProjectInfo
    {
        std::string name;
        AssetHandle defaultSceneHandle = AssetHandle(0);
        AssetHandle defaultWorldHandle = AssetHandle(0);
        std::string gameInstanceClass;

        std::filesystem::path filepath; // the actual project file (.ixproj)
        std::filesystem::path rootDirectory; // project directory
        std::filesystem::path assetDirectory = "Assets";
        std::filesystem::path scriptsDirectory = "Scripts";
        std::filesystem::path assetRegistryFilepath = "AssetRegistry.ixreg";

        physics::Physics3DType physics3DType = physics::Physics3DType::Jolt;
        physics::Physics3DSettings physicsSettings;
        ServerSettings serverSettings;
        EditorSettings editorSettings;
        NavigationSettings navigationSettings;
        ProjectConfiguration configuration = ProjectConfiguration::Debug;
        ProjectOpenMode openMode = ProjectOpenMode::Editor;
        bool generateCSharpProject = true;
    };

    using ProjectCallbackFn = std::function<void(bool)>;

    class IGN_API Project : public Asset
    {
    public:
        Project() = default;
        Project(const ProjectInfo &info);
        ~Project() override;

        void InitScriptEngine();

        std::filesystem::path GetProjectFilepath(const std::filesystem::path &filepath) const;
        std::filesystem::path GetProjectRelativeFilepath(const std::filesystem::path &filepath) const;


        void SetActiveScene(const Ref<Scene> &scene);
        void SetDefaultScene(AssetHandle handle);
        bool BuildSolution(bool forceRebuild = false) const;
        bool BuildSolutionWithLog(bool forceRebuild, std::string &outLog) const;

        void CreateCSharpScript(const std::filesystem::path &filepath);
        void CreateLuaScript(const std::filesystem::path &filepath);
        void CreateScriptableObject(const std::string &className, const std::string &fileName, const std::filesystem::path &targetDirectory);
        void RegenerateCSharpProject() const;
        void SyncLuaTooling() const;

        static const char *ConfigurationToString(ProjectConfiguration config);

        std::vector<std::pair<AssetHandle, AssetMetaData>> ValidateAssetRegistry();
        void SerializeAssetRegistry() const;

        std::filesystem::path GetFilepath() const { return m_Info.rootDirectory / m_Info.filepath; }

        const std::filesystem::path &GetDirectory() const { return m_Info.rootDirectory; }

        std::filesystem::path GetSolutionFilepath() const { return m_Info.rootDirectory / std::string(m_Info.name + ".slnx"); }

        std::filesystem::path GetAssetDirectory() const { return m_Info.rootDirectory / m_Info.assetDirectory; }

        std::filesystem::path GetScriptsDirectory() const { return m_Info.rootDirectory / m_Info.scriptsDirectory; }

        std::filesystem::path GetScriptBinDirectory() const { return m_Info.rootDirectory / "Bin"; }

        std::filesystem::path GetCacheDirectory() const { return m_Info.rootDirectory / ".cache"; }

        std::filesystem::path GetScriptModulePath() const
        {
            std::string configDir = "Debug";
            if (m_Info.configuration == ProjectConfiguration::Release) configDir = "Release";
            else if (m_Info.configuration == ProjectConfiguration::Shipping) configDir = "Shipping";
            return m_Info.rootDirectory / "Bin" / configDir / (m_Info.name + ".dll");
        }

        const std::string GetAssetDisplayName(AssetHandle handle) const;

        virtual bool Serialize(const std::filesystem::path &filepath) override;
        static Ref<Project> Deserialize(const std::filesystem::path &filepath, ProjectOpenMode openMode = ProjectOpenMode::Editor);

        MaterialManager &GetMaterialManager() { return m_MaterialManager; }

        ScriptEngine *GetScriptEngine() { return m_ScriptEngine; }
        ProjectInfo &GetInfo() { return m_Info; }

        WeakRef<Scene> GetActiveSceneWeak() const { return m_ActiveScene; }
        Ref<Scene> LockActiveScene() const { return m_ActiveScene; }

        physics::Physics3D *GetPhysics3D() { return m_Physics3D.get(); }
        physics::Physics2D *GetPhysics2D() { return m_Physics2D.get(); }

        const ServerSettings &GetServerSettings() const { return m_Info.serverSettings; }
        ServerSettings &GetServerSettings() { return m_Info.serverSettings; }

        ProjectConfiguration GetConfiguration() const { return m_Info.configuration; }
        ProjectOpenMode GetOpenMode() const { return m_Info.openMode; }
        bool IsRuntimeMode() const { return m_Info.openMode == ProjectOpenMode::Runtime; }

        static Ref<Project> Create(const ProjectInfo &info);

        static Ref<Project> GetActive();
        static void SetActive(const Ref<Project> &project);
        static Ref<Project> New(const std::string &name, const std::filesystem::path &parentDirectory);
        static Ref<Project> Open(const std::filesystem::path &filepath, ProjectOpenMode openMode = ProjectOpenMode::Editor);
        static bool ParseProjectInfo(const std::filesystem::path &filepath, ProjectInfo &outInfo);
        static Ref<Project> LoadProjectCoreOnWorker(
            const ProjectInfo &info,
            Ref<Scene> &outLoadedScene,
            std::filesystem::path &outScenePath,
            AssetHandle &outSceneHandle);
        static Ref<Project> CreateProjectCoreOnWorker(
            const std::string &name,
            const std::filesystem::path &parentDirectory,
            Ref<Scene> &outLoadedScene,
            std::filesystem::path &outScenePath,
            AssetHandle &outSceneHandle);
        static bool SaveActive();
        static void CloseActive();

        static AssetType GetStaticType() { return AssetType::Project; }
        virtual AssetType GetAssetType() override { return GetStaticType(); }

        bool IsCoreDependenciesUpToDate();

    private:
        static inline Ref<Project> s_ActiveProject = nullptr;

    private:
        void CopyCoreDependencies();
        void OnCoreDependencyChanged(const std::string &path, const filewatch::Event eventType);
        void StartCoreDependencyWatchers();

        void CreateDirectories() const;
        void GenerateProject();

        Ref<Scene> m_ActiveScene;
        ProjectInfo m_Info;

        MaterialManager m_MaterialManager;
        ScriptEngine *m_ScriptEngine = nullptr;

        Scope<physics::Physics2D> m_Physics2D;
        Scope<physics::Physics3D> m_Physics3D;

        std::map<std::string, bool> m_CoreDependencies;
        std::map<std::string, bool> m_CoreDependenciesPending;
        std::vector<Scope<filewatch::FileWatch<std::string>>> m_CoreDependencyWatchers;
        std::mutex m_CoreDependencyMutex;
    };
}

#endif
