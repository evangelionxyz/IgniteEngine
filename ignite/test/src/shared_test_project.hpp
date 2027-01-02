// Copyright (c) 2026 Evangelion Manuhutu

#pragma once
#ifndef IGN_TEST_SHARED_TEST_PROJECT_HPP
#define IGN_TEST_SHARED_TEST_PROJECT_HPP

#include "test_paths.hpp"
#include "ignite/asset/asset_manager.hpp"
#include "ignite/project/project.hpp"
#include "ignite/scene/scene.hpp"

#include <gtest/gtest.h>

#include <filesystem>
#include <string>
#include <string_view>
#include <unordered_set>

namespace ignite::test
{
    struct PhysicsAndCCTestTag
    {
        static constexpr const char *Name = "PhysicsAndCCTest";
        static constexpr bool GenerateCSharpProject = false;
    };

    struct GameplayAndInputTestTag
    {
        static constexpr const char *Name = "GameplayAndInputTest";
        static constexpr bool GenerateCSharpProject = false;
    };

    struct AssetAndSceneTestTag
    {
        static constexpr const char *Name = "AssetAndSceneTest";
        static constexpr bool GenerateCSharpProject = false;
    };

    struct RenderingAndGITestTag
    {
        static constexpr const char *Name = "RenderingAndGITest";
        static constexpr bool GenerateCSharpProject = false;
    };

    struct ScriptingTestTag
    {
        static constexpr const char *Name = "ScriptingTest";
        static constexpr bool GenerateCSharpProject = true;
    };

    class SharedTestProjectManager
    {
    public:
        static Ref<Project> EnsureProject(
            std::string_view groupName,
            bool generateCSharpProject,
            bool buildCSharpOnce = false)
        {
            const std::filesystem::path projectDir = TestProject(groupName);
            const std::filesystem::path projectFile = projectDir / (std::string(groupName) + ".ixproj");

            if (Ref<Project> active = Project::GetActive())
            {
                const std::filesystem::path activeDir = active->GetDirectory().lexically_normal();
                if (active->GetInfo().name == groupName && activeDir == projectDir.lexically_normal())
                {
                    if (generateCSharpProject && buildCSharpOnce)
                    {
                        EnsureCSharpBuiltOnce(active, groupName);
                    }
                    return active;
                }
                Project::CloseActive();
            }

            std::error_code ec;
            std::filesystem::create_directories(projectDir, ec);

            ProjectInfo info;
            const bool parsedExisting =
                std::filesystem::exists(projectFile, ec) &&
                !ec &&
                Project::ParseProjectInfo(projectFile, info);

            if (!parsedExisting)
            {
                info = ProjectInfo{};
                info.name = std::string(groupName);
                info.rootDirectory = projectDir;
                info.filepath = projectFile;
                info.assetDirectory = "Assets";
                info.scriptsDirectory = "Scripts";
                info.assetRegistryFilepath = "AssetRegistry.ixreg";
                info.configuration = ProjectConfiguration::Debug;
            }
            info.openMode = ProjectOpenMode::Editor;
            info.generateCSharpProject = generateCSharpProject;

            Ref<Project> project = Project::Create(info);
            if (!project)
                return nullptr;

            Project::SetActive(project);

            if (!parsedExisting || !std::filesystem::exists(projectFile, ec))
            {
                project->Serialize(projectFile);
            }
            else
            {
                project->SerializeAssetRegistry();
            }

            if (generateCSharpProject && buildCSharpOnce)
            {
                EnsureCSharpBuiltOnce(project, groupName);
            }

            return project;
        }

        static Ref<Scene> ResetActiveScene()
        {
            Ref<Project> project = Project::GetActive();
            if (!project)
                return nullptr;

            if (Ref<Scene> prevScene = project->LockActiveScene())
            {
                prevScene->OnStop();
            }

            Ref<Scene> newScene = Scene::Create(project.get());
            project->SetActiveScene(newScene);
            return newScene;
        }

        static std::filesystem::path GetSubdir(
            std::string_view groupName,
            std::string_view testCaseName,
            bool cleanFirst = true)
        {
            std::filesystem::path dir = TestProject(groupName) / "Assets" / "Tests" / testCaseName;
            std::error_code ec;
            if (cleanFirst && std::filesystem::exists(dir, ec))
            {
                std::filesystem::remove_all(dir, ec);
            }
            std::filesystem::create_directories(dir, ec);
            return dir;
        }

        static void EnsureCSharpBuiltOnce(const Ref<Project> &project, std::string_view groupName)
        {
            if (!project || !project->GetInfo().generateCSharpProject)
                return;

            std::string key(groupName);
            auto &built = GetBuiltProjects();
            if (built.contains(key) && std::filesystem::exists(project->GetScriptModulePath()))
                return;

            if (!project->GetScriptEngine())
            {
                project->InitScriptEngine();
            }

            if (project->BuildSolution(false))
            {
                built.insert(std::move(key));
            }
        }

    private:
        static std::unordered_set<std::string> &GetBuiltProjects()
        {
            static std::unordered_set<std::string> s_Built;
            return s_Built;
        }
    };

    template<typename ProjectTag>
    class SharedTestProjectFixture : public ::testing::Test
    {
    protected:
        static void SetUpTestSuite()
        {
            s_Project = SharedTestProjectManager::EnsureProject(
                ProjectTag::Name,
                ProjectTag::GenerateCSharpProject,
                ProjectTag::GenerateCSharpProject);
            ASSERT_NE(s_Project, nullptr) << "Failed to initialize shared test project: " << ProjectTag::Name;
        }

        static void TearDownTestSuite()
        {
            s_Project.reset();
            Project::CloseActive();
        }

        void SetUp() override
        {
            if (!s_Project)
            {
                s_Project = SharedTestProjectManager::EnsureProject(
                    ProjectTag::Name,
                    ProjectTag::GenerateCSharpProject,
                    ProjectTag::GenerateCSharpProject);
            }
            ASSERT_NE(s_Project, nullptr);
            m_Scene = SharedTestProjectManager::ResetActiveScene();
        }

        void TearDown() override
        {
            if (m_Scene)
            {
                m_Scene->OnStop();
                m_Scene.reset();
            }
        }

        static Ref<Project> GetProject() { return s_Project; }
        static std::filesystem::path GetProjectDir() { return TestProject(ProjectTag::Name); }
        static std::filesystem::path GetAssetDir() { return s_Project ? s_Project->GetAssetDirectory() : (TestProject(ProjectTag::Name) / "Assets"); }

        static std::filesystem::path GetSubdir(std::string_view testCaseName, bool cleanFirst = true)
        {
            return SharedTestProjectManager::GetSubdir(ProjectTag::Name, testCaseName, cleanFirst);
        }

        std::filesystem::path GetCurrentTestSubdir(bool cleanFirst = true) const
        {
            const auto *info = ::testing::UnitTest::GetInstance()->current_test_info();
            const std::string subdirName = info
                ? (std::string(info->test_suite_name()) + "_" + info->name())
                : "DefaultTest";
            return GetSubdir(subdirName, cleanFirst);
        }

        Ref<Scene> ResetActiveScene()
        {
            m_Scene = SharedTestProjectManager::ResetActiveScene();
            return m_Scene;
        }

    protected:
        static inline Ref<Project> s_Project = nullptr;
        Ref<Scene> m_Scene = nullptr;
    };

    using PhysicsAndCCTestFixture     = SharedTestProjectFixture<PhysicsAndCCTestTag>;
    using GameplayAndInputTestFixture = SharedTestProjectFixture<GameplayAndInputTestTag>;
    using AssetAndSceneTestFixture    = SharedTestProjectFixture<AssetAndSceneTestTag>;
    using RenderingAndGITestFixture   = SharedTestProjectFixture<RenderingAndGITestTag>;
    using ScriptingTestFixture        = SharedTestProjectFixture<ScriptingTestTag>;
}

#endif
