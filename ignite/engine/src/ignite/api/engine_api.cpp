// Copyright (c) 2026 Evangelion Manuhutu

#include "ignite_pch.hpp"
#include "engine_api.h"
#include "ignite/core/application.hpp"
#include "ignite/core/agent_controller.hpp"
#include "ignite/core/path_validator.hpp"
#include "ignite/core/command.hpp"
#include "ignite/core/layer.hpp"
#include "ignite/graphics/window.hpp"
#include "ignite/core/device/device_manager.hpp"
#include "ignite/project/project.hpp"
#include "ignite/project/asset_cooker.hpp"
#include "ignite/project/game_packager.hpp"
#include "ignite/scene/scene.hpp"
#include "ignite/scene/scene_camera.hpp"
#include "ignite/scene/scene_manager.hpp"
#include "ignite/scene/component.hpp"
#include "ignite/graphics/renderer.hpp"
#include "ignite/graphics/renderer/scene_renderer.hpp"
#include "ignite/asset/asset_manager.hpp"
#include "ignite/scene/editor_camera.hpp"
#include "ignite/core/input/key_event.hpp"
#include "ignite/core/input/mouse_event.hpp"
#include "ignite/core/input/input_system.hpp"
#include "ignite/core/input/enhanced_input.hpp"
#include "ignite/graphics/vfx/vfx_effect.hpp"
#include "ignite/audio/audio_mixer.hpp"
#include "ignite/audio/sound_cue.hpp"
#include "ignite/audio/surface_audio_table.hpp"
#include "ignite/scripting/csharp_script.hpp"
#include "ignite/graphics/ui/game_ui_system.hpp"
#include "ignite/serializer/scene_serializer.hpp"
#include "ignite/scene/prefab.hpp"
#include "ignite/scene/entity_reparent_command.hpp"
#include "ignite/scene/entity_destroy_command.hpp"
#include "ignite/scene/entity_rename_command.hpp"
#include "ignite/scene/entity_command_manager.hpp"
#include "ignite/asset/asset_importer.hpp"
#include "ignite/asset/asset_worker.hpp"
#include "ignite/graphics/texture.hpp"
#include "ignite/graphics/thumbnail_generator.hpp"
#include "ignite/serializer/binary_serializer.hpp"
#include "ignite/serializer/asset_json_exporter.hpp"
#include "ignite/net/network_manager.hpp"
#include "ignite/graphics/shader.hpp"
#include "ignite/physics/2d/physics_2d_component.hpp"
#include "ignite/graphics/objects/material.hpp"
#include "ignite/graphics/objects/material_2d.hpp"
#include "ignite/scene/sprite_sheet.hpp"
#include "ignite/animation/animation_2d.hpp"
#include "ignite/animation/animator/animator_controller.hpp"
#include "ignite/animation/animator/animator_controller_2d.hpp"
#include "ignite/animation/blend_space.hpp"
#include "ignite/animation/animation_montage.hpp"
#include "ignite/animation/locomotion.hpp"
#include "ignite/graphics/ui/widget_canvas.hpp"
#include "ignite/terrain/terrain.hpp"
#include "ignite/scripting/script_engine.hpp"
#include "ignite/scripting/script_class.hpp"
#include "ignite/scripting/lua/lua_script.hpp"
#include "ignite/animation/skeleton.hpp"
#include <nlohmann/json.hpp>

#include "native_embedded_app.h"
#include "editor_host_layer.h"
#ifdef _WIN32
#include <windows.h>
#include <shellapi.h>
#endif

#include <glm/glm.hpp>
#include <glm/gtx/quaternion.hpp>
#include <SDL3/SDL_hints.h>
#include <imgui.h>
#include <unordered_set>
#include <vector>
#include <cstring>

static ignite::NativeEmbeddedApp *s_EmbeddedApp = nullptr;
static bool s_HasLastInjectedMouse = false;
static float s_LastInjectedMouseX = 0.0f;
static float s_LastInjectedMouseY = 0.0f;
static bool s_HasLastGameMouse = false;
static float s_LastGameMouseX = 0.0f;
static float s_LastGameMouseY = 0.0f;

// Thread-local string buffers for returning strings to host safely across FFI
static thread_local std::string s_ProjectNameBuffer;
static thread_local std::string s_ProjectDirBuffer;
static thread_local std::string s_ProjectFilePathBuffer;
static thread_local std::string s_ProjectAssetDirBuffer;
static thread_local std::string s_SceneHierarchyBuffer;
static thread_local std::string s_SceneFilePathBuffer;
static thread_local std::string s_UndoNameBuffer;
static thread_local std::string s_RedoNameBuffer;
static thread_local std::string s_JsonResultBuffer;
static thread_local std::string s_PrefabPathBuffer;
static thread_local std::string s_LastErrorBuffer;

// Shared state for asynchronous C# builds and project open/create jobs.
struct AsyncScriptBuildState
{
    std::mutex mutex;
    int32_t state = 0; // 0=idle, 1=building, 2=succeeded, 3=failed
    uint64_t revision = 0;
    std::string summary;
    std::string fullLog;
};
static AsyncScriptBuildState s_AsyncScriptBuild;

struct AsyncProjectOpState
{
    std::mutex mutex;
    int32_t state = 0;  // 0=idle, 1=running, 2=succeeded, 3=failed
    int32_t opKind = 0; // 0=none, 1=open, 2=create
    uint64_t revision = 0;
    std::string projectPath;
    std::string status;
    std::string error;
};
static AsyncProjectOpState s_AsyncProjectOp;

static void CopyFixedString(char *dst, size_t dstSize, std::string_view src)
{
    if (!dst || dstSize == 0)
        return;
    const size_t n = std::min(src.size(), dstSize - 1);
    if (n > 0)
        std::memcpy(dst, src.data(), n);
    dst[n] = '\0';
}

static std::string SummarizeBuildLog(std::string_view log, bool ok)
{
    if (ok)
        return "C# build succeeded";
    size_t pos = 0;
    std::string_view firstNonEmpty;
    while (pos < log.size())
    {
        size_t end = log.find('\n', pos);
        if (end == std::string_view::npos)
            end = log.size();
        std::string_view line = log.substr(pos, end - pos);
        while (!line.empty() && (line.back() == '\r' || line.back() == ' '))
            line.remove_suffix(1);
        while (!line.empty() && line.front() == ' ')
            line.remove_prefix(1);
        if (!line.empty())
        {
            if (line.find("error ") != std::string_view::npos)
                return std::string(line.substr(0, 120));
            if (firstNonEmpty.empty())
                firstNonEmpty = line;
        }
        pos = end + 1;
    }
    if (!firstNonEmpty.empty())
        return std::string(firstNonEmpty.substr(0, 120));
    return "C# build failed (see Console)";
}

static void SetLastError(std::string_view message)
{
    s_LastErrorBuffer.assign(message.data(), message.size());
}

static void ClearLastError()
{
    s_LastErrorBuffer.clear();
}

static bool IsPhysicsBodyTypeValid(int bodyType)
{
    return bodyType >= static_cast<int>(ignite::physics::BodyType::Static) &&
           bodyType <= static_cast<int>(ignite::physics::BodyType::Dynamic);
}

struct IgniteAssetRegistrySnapshot
{
    ignite::AssetRegistrySnapshotData data;
};

namespace helper
{
    static Ref<ignite::Scene> GetActiveScene()
    {
        Ref<ignite::Scene> sc;

        if (s_EmbeddedApp && s_EmbeddedApp->GetEditorHostLayer())
        {
            sc = s_EmbeddedApp->GetEditorHostLayer()->GetActiveScene();
        }

        if (!sc)
        {
            if (Ref<ignite::Project> activeProject = ignite::Project::GetActive())
            {
                return activeProject->LockActiveScene();
            }
        }

        return sc;
    }

    /// Returns unique, valid selected roots in caller order, excluding descendants
    /// whose selected ancestor already represents their complete subtree.
    static std::vector<ignite::UUID> FilterSelectedRoots(ignite::Scene *scene, const uint64_t *uuids, uint32_t count)
    {
        std::vector<ignite::UUID> roots;
        if (!scene || !uuids || count == 0)
            return roots;

        std::unordered_set<uint64_t> selected;
        selected.reserve(count);
        for (uint32_t i = 0; i < count; ++i)
        {
            const uint64_t raw = uuids[i];
            if (raw != 0 && ignite::SceneManager::GetEntity(scene, ignite::UUID(raw)).IsValid())
                selected.insert(raw);
        }

        std::unordered_set<uint64_t> visited;
        visited.reserve(selected.size());
        roots.reserve(selected.size());
        for (uint32_t i = 0; i < count; ++i)
        {
            const uint64_t raw = uuids[i];
            if (raw == 0 || !selected.contains(raw) || !visited.insert(raw).second)
                continue;

            ignite::Entity entity = ignite::SceneManager::GetEntity(scene, ignite::UUID(raw));
            if (!entity.IsValid())
                continue;

            bool hasSelectedAncestor = false;
            ignite::UUID parent = entity.GetComponent<ignite::IDComponent>().parent;
            while (parent != ignite::UUID(0))
            {
                if (selected.contains(static_cast<uint64_t>(parent)))
                {
                    hasSelectedAncestor = true;
                    break;
                }
                ignite::Entity parentEntity = ignite::SceneManager::GetEntity(scene, parent);
                if (!parentEntity.IsValid())
                    break;
                parent = parentEntity.GetComponent<ignite::IDComponent>().parent;
            }
            if (!hasSelectedAncestor)
                roots.emplace_back(raw);
        }
        return roots;
    }
}

extern "C"
{
IGN_API void Ignite_SetHostOwnsMessageLoop(bool hostOwns)
{
    SDL_SetHint(SDL_HINT_WINDOWS_ENABLE_MESSAGELOOP, hostOwns ? "0" : "1");
}

IGN_API bool Ignite_Init(const IgniteAppConfig *config)
{
    ClearLastError();
    if (s_EmbeddedApp)
    {
        return true;
    }

    if (config && (config->width == 0 || config->height == 0))
    {
        SetLastError("Invalid viewport dimensions: width and height must be greater than zero.");
        return false;
    }

    ignite::Logger::Init();

    ignite::ApplicationCreateInfo createInfo{};
    createInfo.name = "Ignite Viewport";
    createInfo.version = IGN_ENGINE_VERSION;
    createInfo.width = config ? config->width : 1280;
    createInfo.height = config ? config->height : 720;
    createInfo.offscreen = config ? config->offscreen : false;
    createInfo.nativeWindowHandle = config ? config->nativeWindowHandle : nullptr;
    createInfo.useGui = false; // GPUI hosts UI; EditorHostLayer updates Gizmo with explicit InputSystem state

    if (config)
    {
        createInfo.graphicsApi = (config->graphicsApi == 1) ? nri::GraphicsAPI::D3D12 : nri::GraphicsAPI::VK;
    }
    else
    {
        createInfo.graphicsApi = nri::GraphicsAPI::VK;
    }

    s_EmbeddedApp = new ignite::NativeEmbeddedApp(createInfo);
    return s_EmbeddedApp != nullptr;
}

IGN_API void Ignite_Tick(float deltaTime)
{
    if (s_EmbeddedApp)
    {
        s_EmbeddedApp->Tick(deltaTime);
    }
}

IGN_API void Ignite_Resize(uint32_t width, uint32_t height)
{
    if (s_EmbeddedApp)
    {
        s_EmbeddedApp->ResizeEmbedded(width, height);
    }
}

IGN_API void Ignite_ResizeCamera(uint32_t width, uint32_t height)
{
    if (s_EmbeddedApp)
    {
        s_EmbeddedApp->ResizeCamera(width, height);
    }
}

IGN_API void Ignite_Shutdown()
{
    if (s_EmbeddedApp)
    {
        delete s_EmbeddedApp;
        s_EmbeddedApp = nullptr;
        ignite::Logger::Shutdown();
    }
}

IGN_API void *Ignite_GetNativeWindow()
{
    if (s_EmbeddedApp && s_EmbeddedApp->GetWindow())
    {
        return (void*)s_EmbeddedApp->GetWindow()->GetNativeWindow();
    }
    return nullptr;
}

IGN_API void *Ignite_GetSharedTextureHandle()
{
    ignite::DeviceManager *dm = ignite::DeviceManager::GetInstance();
    if (dm)
    {
        return dm->GetSharedBackBufferHandle();
    }
    return nullptr;
}

IGN_API bool Ignite_Viewport_GetSharedSurfaceInfo(IgniteSharedSurfaceInfo *outInfo)
{
    if (!outInfo)
        return false;

    ignite::DeviceManager *dm = ignite::DeviceManager::GetInstance();
    if (!dm)
        return false;

    ignite::DeviceManager::SharedSurfaceInfo info{};
    if (!dm->GetSharedBackBufferInfo(info))
        return false;

    outInfo->sharedTextureHandle = info.sharedTextureHandle;
    outInfo->sharedFenceHandle = info.sharedFenceHandle;
    outInfo->fenceValue = info.fenceValue;
    outInfo->surfaceGeneration = info.surfaceGeneration;
    outInfo->width = info.width;
    outInfo->height = info.height;
    outInfo->dxgiFormat = info.dxgiFormat;
    outInfo->bufferIndex = info.bufferIndex;
    return true;
}

IGN_API bool Ignite_ReadbackViewportPixels(void *outBuffer, uint32_t bufferSize)
{
    if (!outBuffer || bufferSize == 0)
    {
        SetLastError("Readback buffer is null or zero-sized.");
        return false;
    }
    ignite::DeviceManager *dm = ignite::DeviceManager::GetInstance();
    if (dm)
    {
        return dm->ReadbackBackBuffer(outBuffer, bufferSize);
    }
    return false;
}

IGN_API void Ignite_SetLogCallback(IgniteLogCallback callback)
{
    ignite::Logger::SetLogCallback(callback);
}

IGN_API const char *Ignite_GetLastError()
{
    return s_LastErrorBuffer.c_str();
}

static std::mutex s_ThumbPendingMutex;
static std::unordered_set<uint64_t> s_ThumbPendingHandles;

static void ClearPendingThumbnailHandles()
{
    std::lock_guard<std::mutex> lock(s_ThumbPendingMutex);
    s_ThumbPendingHandles.clear();
}

// ======================================
// Project API
// ======================================
IGN_API bool Ignite_Project_New(const char *name, const char *parentDirectory)
{
    ClearLastError();
    if (!name || !*name || !parentDirectory || !*parentDirectory)
    {
        SetLastError("Project name and parent directory are required.");
        return false;
    }

    std::string nameError;
    if (!ignite::validation::ValidateProjectName(name, &nameError))
    {
        SetLastError(nameError);
        return false;
    }

    std::error_code ec;
    const std::filesystem::path parentPath(parentDirectory);
    if (!std::filesystem::exists(parentPath, ec) || !std::filesystem::is_directory(parentPath, ec))
    {
        SetLastError("Parent directory does not exist.");
        return false;
    }
    const std::filesystem::path targetDir = parentPath / name;
    if (std::filesystem::exists(targetDir, ec))
    {
        SetLastError("Project directory already exists.");
        return false;
    }

    // Release all resources of any currently open project before creating the next one.
    ClearPendingThumbnailHandles();
    if (s_EmbeddedApp)
        s_EmbeddedApp->ProjectClose();
    ignite::Project::CloseActive();

    // Run project creation and renderer reset on the calling (main/engine) thread
    // so GPU teardown in OnOpenProject never runs off the UI/render owner thread.
    Ref<ignite::Project> proj = ignite::Project::New(name, parentDirectory);
    if (!proj)
    {
        if (s_LastErrorBuffer.empty())
            SetLastError("Failed to create project. Verify parent directory exists and project folder does not already exist.");
        return false;
    }

    if (s_EmbeddedApp && s_EmbeddedApp->GetEditorHostLayer())
    {
        s_EmbeddedApp->GetEditorHostLayer()->OnOpenProject();
    }
    return true;
}

IGN_API bool Ignite_Project_Open(const char *filepath)
{
    ClearLastError();
    if (!filepath || !*filepath)
    {
        SetLastError("Project filepath is empty.");
        return false;
    }

    const std::filesystem::path projectPath(filepath);
    if (!ignite::validation::HasAllowedExtension(projectPath, { ".ixproj" }))
    {
        SetLastError("Invalid project file extension. Expected .ixproj.");
        return false;
    }

    std::error_code ec;
    if (!std::filesystem::exists(projectPath, ec) || !std::filesystem::is_regular_file(projectPath, ec))
    {
        SetLastError("Project file does not exist.");
        return false;
    }

    ignite::ProjectInfo info;
    if (!ignite::Project::ParseProjectInfo(projectPath, info))
    {
        SetLastError("Invalid or incomplete .ixproj file.");
        return false;
    }

    // Release all resources of any currently open project before opening the next one.
    ClearPendingThumbnailHandles();
    if (s_EmbeddedApp)
        s_EmbeddedApp->ProjectClose();
    ignite::Project::CloseActive();

    // Execute Project::Open and OnOpenProject on the calling (main) thread to avoid
    // off-thread GPU/renderer teardown hazards.
    Ref<ignite::Project> project = ignite::Project::Open(projectPath);
    if (!project)
    {
        if (s_LastErrorBuffer.empty())
            SetLastError("Failed to open project file.");
        return false;
    }

    if (s_EmbeddedApp && s_EmbeddedApp->GetEditorHostLayer())
    {
        s_EmbeddedApp->GetEditorHostLayer()->OnOpenProject();
    }
    return true;
}

IGN_API bool Ignite_Project_NewAsync(const char *name, const char *parentDirectory)
{
    ClearLastError();
    if (!name || !*name || !parentDirectory || !*parentDirectory)
    {
        SetLastError("Project name and parent directory are required.");
        return false;
    }

    std::string nameError;
    if (!ignite::validation::ValidateProjectName(name, &nameError))
    {
        SetLastError(nameError);
        return false;
    }

    std::error_code ec;
    const std::filesystem::path parentPath(parentDirectory);
    if (!std::filesystem::exists(parentPath, ec) || !std::filesystem::is_directory(parentPath, ec))
    {
        SetLastError("Parent directory does not exist.");
        return false;
    }
    const std::filesystem::path targetDir = parentPath / name;
    if (std::filesystem::exists(targetDir, ec))
    {
        SetLastError("Project directory already exists.");
        return false;
    }

    {
        std::lock_guard<std::mutex> lock(s_AsyncProjectOp.mutex);
        if (s_AsyncProjectOp.state == 1)
        {
            SetLastError("Another project operation is already in progress.");
            return false;
        }
        s_AsyncProjectOp.state = 1;
        s_AsyncProjectOp.opKind = 2;
        s_AsyncProjectOp.revision++;
        s_AsyncProjectOp.projectPath = (targetDir / (std::string(name) + ".ixproj")).generic_string();
        s_AsyncProjectOp.status = "Preparing project directory...";
        s_AsyncProjectOp.error.clear();
    }

    // Tear down any active project on the main thread before worker creation begins.
    ClearPendingThumbnailHandles();
    if (s_EmbeddedApp)
    {
        s_EmbeddedApp->ProjectClose();
    }
    ignite::Project::CloseActive();

    const std::string nameStr(name);
    const std::string parentStr(parentDirectory);
    ignite::AssetWorker::SubmitJob("Creating project...", [nameStr, parentStr]()
    {
        Ref<ignite::Scene> preloadedScene;
        std::filesystem::path scenePath;
        ignite::AssetHandle sceneHandle(0);
        Ref<ignite::Project> project = ignite::Project::CreateProjectCoreOnWorker(
            nameStr, parentStr, preloadedScene, scenePath, sceneHandle);
        if (!project)
        {
            std::lock_guard<std::mutex> lock(s_AsyncProjectOp.mutex);
            s_AsyncProjectOp.state = 3;
            s_AsyncProjectOp.revision++;
            s_AsyncProjectOp.error = "Failed to create project. Check Console log for details.";
            ignite::AssetWorker::ReportStatus("Ready", 1.0f);
            return;
        }

        ignite::Shader::PrecompileAllShaders([](size_t done, size_t total, const std::string &name)
        {
            const float ratio = total > 0 ? (0.4f + 0.55f * (static_cast<float>(done) / static_cast<float>(total))) : 0.9f;
            const std::string label = done < total
                ? std::format("Compiling shaders ({}/{}) {}...", done + 1, total, name)
                : std::string("Finalizing project...");
            {
                std::lock_guard<std::mutex> lock(s_AsyncProjectOp.mutex);
                s_AsyncProjectOp.status = label;
                s_AsyncProjectOp.revision++;
            }
            ignite::AssetWorker::ReportStatus(label, ratio);
        });

        ignite::Application::SubmitToMainThread([project, preloadedScene, scenePath, sceneHandle]()
        {
            ignite::Project::SetActive(project);
            project->InitScriptEngine();
            if (s_EmbeddedApp && s_EmbeddedApp->GetEditorHostLayer())
            {
                s_EmbeddedApp->GetEditorHostLayer()->OnOpenProjectWithScene(
                    project, preloadedScene, scenePath, sceneHandle);
            }
            {
                std::lock_guard<std::mutex> lock(s_AsyncProjectOp.mutex);
                s_AsyncProjectOp.state = 2;
                s_AsyncProjectOp.revision++;
                s_AsyncProjectOp.projectPath = project->GetFilepath().generic_string();
                s_AsyncProjectOp.status = "Project created";
                s_AsyncProjectOp.error.clear();
            }
            ignite::AssetWorker::ReportStatus("Ready", 1.0f);
        });
    });
    return true;
}

IGN_API bool Ignite_Project_OpenAsync(const char *filepath)
{
    ClearLastError();
    if (!filepath || !*filepath)
    {
        SetLastError("Project filepath is empty.");
        return false;
    }

    const std::filesystem::path projectPath(filepath);
    if (!ignite::validation::HasAllowedExtension(projectPath, { ".ixproj" }))
    {
        SetLastError("Invalid project file extension. Expected .ixproj.");
        return false;
    }

    std::error_code ec;
    if (!std::filesystem::exists(projectPath, ec) || !std::filesystem::is_regular_file(projectPath, ec))
    {
        SetLastError("Project file does not exist.");
        return false;
    }

    ignite::ProjectInfo info;
    if (!ignite::Project::ParseProjectInfo(projectPath, info))
    {
        SetLastError("Invalid or incomplete .ixproj file.");
        return false;
    }

    {
        std::lock_guard<std::mutex> lock(s_AsyncProjectOp.mutex);
        if (s_AsyncProjectOp.state == 1)
        {
            SetLastError("Another project operation is already in progress.");
            return false;
        }
        s_AsyncProjectOp.state = 1;
        s_AsyncProjectOp.opKind = 1;
        s_AsyncProjectOp.revision++;
        s_AsyncProjectOp.projectPath = projectPath.generic_string();
        s_AsyncProjectOp.status = "Closing previous project...";
        s_AsyncProjectOp.error.clear();
    }

    // Close active GPU scene/project cleanly on the main thread before starting worker I/O.
    ClearPendingThumbnailHandles();
    if (s_EmbeddedApp)
    {
        s_EmbeddedApp->ProjectClose();
    }
    ignite::Project::CloseActive();

    ignite::AssetWorker::SubmitJob("Opening project...", [info = std::move(info)]()
    {
        Ref<ignite::Scene> preloadedScene;
        std::filesystem::path scenePath;
        ignite::AssetHandle sceneHandle(0);
        Ref<ignite::Project> project = ignite::Project::LoadProjectCoreOnWorker(
            info, preloadedScene, scenePath, sceneHandle);
        if (!project)
        {
            std::lock_guard<std::mutex> lock(s_AsyncProjectOp.mutex);
            s_AsyncProjectOp.state = 3;
            s_AsyncProjectOp.revision++;
            s_AsyncProjectOp.error = "Failed to load project file.";
            ignite::AssetWorker::ReportStatus("Ready", 1.0f);
            return;
        }

        ignite::Shader::PrecompileAllShaders([](size_t done, size_t total, const std::string &name)
        {
            const float ratio = total > 0 ? (0.4f + 0.55f * (static_cast<float>(done) / static_cast<float>(total))) : 0.9f;
            const std::string label = done < total
                ? std::format("Compiling shaders ({}/{}) {}...", done + 1, total, name)
                : std::string("Finalizing project...");
            {
                std::lock_guard<std::mutex> lock(s_AsyncProjectOp.mutex);
                s_AsyncProjectOp.status = label;
                s_AsyncProjectOp.revision++;
            }
            ignite::AssetWorker::ReportStatus(label, ratio);
        });

        ignite::Application::SubmitToMainThread([project, preloadedScene, scenePath, sceneHandle]()
        {
            ignite::Project::SetActive(project);
            project->InitScriptEngine();
            if (s_EmbeddedApp && s_EmbeddedApp->GetEditorHostLayer())
            {
                s_EmbeddedApp->GetEditorHostLayer()->OnOpenProjectWithScene(
                    project, preloadedScene, scenePath, sceneHandle);
            }
            {
                std::lock_guard<std::mutex> lock(s_AsyncProjectOp.mutex);
                s_AsyncProjectOp.state = 2;
                s_AsyncProjectOp.revision++;
                s_AsyncProjectOp.projectPath = project->GetFilepath().generic_string();
                s_AsyncProjectOp.status = "Project opened";
                s_AsyncProjectOp.error.clear();
            }
            ignite::AssetWorker::ReportStatus("Ready", 1.0f);
        });
    });
    return true;
}

IGN_API bool Ignite_Project_GetAsyncOpStatus(IgniteAsyncProjectOpStatus *outStatus)
{
    if (!outStatus)
        return false;
    *outStatus = {};
    std::lock_guard<std::mutex> lock(s_AsyncProjectOp.mutex);
    outStatus->state = s_AsyncProjectOp.state;
    outStatus->opKind = s_AsyncProjectOp.opKind;
    outStatus->revision = s_AsyncProjectOp.revision;
    CopyFixedString(outStatus->projectPath, sizeof(outStatus->projectPath), s_AsyncProjectOp.projectPath);
    std::string liveStatus = s_AsyncProjectOp.status;
    if (s_AsyncProjectOp.state == 1)
    {
        const std::string workerStatus = ignite::AssetWorker::GetLastStatus();
        if (!workerStatus.empty() && workerStatus != "Ready")
            liveStatus = workerStatus;
    }
    CopyFixedString(outStatus->status, sizeof(outStatus->status), liveStatus);
    CopyFixedString(outStatus->error, sizeof(outStatus->error), s_AsyncProjectOp.error);
    return true;
}

IGN_API bool Ignite_Project_Save()
{
    if (!s_EmbeddedApp)
    {
        SetLastError("Engine is not initialized.");
        return false;
    }
    return s_EmbeddedApp->ProjectSave();
}

IGN_API void Ignite_Project_Close()
{
    ClearPendingThumbnailHandles();
    if (!s_EmbeddedApp)
    {
        ignite::Project::CloseActive();
        return;
    }
    s_EmbeddedApp->ProjectClose();
}

IGN_API bool Ignite_Project_IsOpen()
{
    return ignite::Project::GetActive() != nullptr;
}

IGN_API const char *Ignite_Project_GetName()
{
    if (Ref<ignite::Project> active = ignite::Project::GetActive())
    {
        s_ProjectNameBuffer = active->GetInfo().name;
        return s_ProjectNameBuffer.c_str();
    }
    return "";
}

IGN_API const char *Ignite_Project_GetDirectory()
{
    if (Ref<ignite::Project> active = ignite::Project::GetActive())
    {
        s_ProjectDirBuffer = active->GetDirectory().generic_string();
        return s_ProjectDirBuffer.c_str();
    }
    return "";
}

IGN_API const char *Ignite_Project_GetFilePath()
{
    if (Ref<ignite::Project> active = ignite::Project::GetActive())
    {
        s_ProjectFilePathBuffer = active->GetFilepath().generic_string();
        return s_ProjectFilePathBuffer.c_str();
    }
    return "";
}

IGN_API const char *Ignite_Project_GetAssetDirectory()
{
    if (Ref<ignite::Project> active = ignite::Project::GetActive())
    {
        s_ProjectAssetDirBuffer = active->GetAssetDirectory().generic_string();
        return s_ProjectAssetDirBuffer.c_str();
    }
    return "";
}

// Asset Manager API
IGN_API uint32_t Ignite_AssetManager_GetAssetCount()
{
    if (auto am = ignite::AssetManager::GetInstance())
        return am->GetAssetRegistryCount();
    return 0;
}

IGN_API uint64_t Ignite_AssetManager_GetAssetRegistryRevision()
{
    if (auto am = ignite::AssetManager::GetInstance())
        return am->GetAssetRegistryRevision();
    return 0;
}

IGN_API void Ignite_AssetManager_Refresh()
{
    if (auto am = ignite::AssetManager::GetInstance())
    {
        if (auto project = ignite::Project::GetActive())
            project->ValidateAssetRegistry();
    }
}

IGN_API IgniteAssetRegistrySnapshot *Ignite_AssetRegistry_CreateSnapshot()
{
    auto *am = ignite::AssetManager::GetInstance();
    if (!am)
        return nullptr;

    auto *snapshot = new IgniteAssetRegistrySnapshot();
    snapshot->data = am->GetAssetRegistrySnapshot();
    return snapshot;
}

IGN_API void Ignite_AssetRegistry_DestroySnapshot(IgniteAssetRegistrySnapshot *snapshot)
{
    delete snapshot;
}

IGN_API uint64_t Ignite_AssetRegistry_GetSnapshotRevision(const IgniteAssetRegistrySnapshot *snapshot)
{
    return snapshot ? snapshot->data.revision : 0;
}

IGN_API uint32_t Ignite_AssetRegistry_GetSnapshotCount(const IgniteAssetRegistrySnapshot *snapshot)
{
    return snapshot ? static_cast<uint32_t>(snapshot->data.entries.size()) : 0;
}

IGN_API bool Ignite_AssetRegistry_GetSnapshotEntry(
    const IgniteAssetRegistrySnapshot *snapshot, uint32_t index, IgniteAssetRegistryEntry *outEntry)
{
    if (!snapshot || !outEntry || index >= snapshot->data.entries.size())
        return false;

    const auto &entry = snapshot->data.entries[index];
    if (entry.filepath.size() > UINT32_MAX)
        return false;

    outEntry->handle = static_cast<uint64_t>(entry.handle);
    outEntry->assetType = static_cast<uint32_t>(entry.type);
    outEntry->loaded = entry.loaded ? 1u : 0u;
    outEntry->pathLength = static_cast<uint32_t>(entry.filepath.size());
    return true;
}

IGN_API bool Ignite_AssetRegistry_CopySnapshotPath(
    const IgniteAssetRegistrySnapshot *snapshot, uint32_t index, char *outPath, uint32_t outCapacity)
{
    if (!snapshot || !outPath || index >= snapshot->data.entries.size())
        return false;

    const std::string &path = snapshot->data.entries[index].filepath;
    if (path.size() >= outCapacity)
        return false;

    std::memcpy(outPath, path.data(), path.size());
    outPath[path.size()] = '\0';
    return true;
}

// ======================================
// Editor Camera API
// ======================================

IGN_API void Ignite_Camera_SetNavigationMode(int mode)
{
    if (s_EmbeddedApp)
        s_EmbeddedApp->SetCameraNavigationMode(mode);
}

IGN_API int Ignite_Camera_GetNavigationMode()
{
    if (s_EmbeddedApp)
        return s_EmbeddedApp->GetCameraNavigationMode();
    return 0;
}

IGN_API bool Ignite_Camera_GetState(IgniteCameraState *outState)
{
    if (!outState || !s_EmbeddedApp || !s_EmbeddedApp->GetEditorHostLayer())
        return false;

    auto &cam = s_EmbeddedApp->GetEditorHostLayer()->GetEditorCamera();
    outState->translation[0] = cam.position.x;
    outState->translation[1] = cam.position.y;
    outState->translation[2] = cam.position.z;
    outState->yaw = cam.yaw;
    outState->pitch = cam.pitch;
    outState->fov = cam.fov;
    outState->farPlane = cam.farPlane;
    outState->nearPlane = cam.nearPlane;
    outState->orthoSize = cam.orthoSize;
    outState->distance = cam.GetDistance();
    const glm::vec3 &target = cam.GetTarget();
    outState->focusTarget[0] = target.x;
    outState->focusTarget[1] = target.y;
    outState->focusTarget[2] = target.z;
    outState->projectionType = static_cast<int32_t>(cam.projectionType);
    return true;
}

IGN_API bool Ignite_Camera_SetState(const IgniteCameraState *state)
{
    if (!state || !s_EmbeddedApp || !s_EmbeddedApp->GetEditorHostLayer())
        return false;

    const bool validTranslation = ignite::validation::IsFiniteVec3(
        glm::vec3(state->translation[0], state->translation[1], state->translation[2]));
    const bool validTarget = ignite::validation::IsFiniteVec3(
        glm::vec3(state->focusTarget[0], state->focusTarget[1], state->focusTarget[2]));
    if (!validTranslation || !validTarget ||
        !ignite::validation::IsFiniteFloat(state->yaw) ||
        !ignite::validation::IsFiniteFloat(state->pitch) ||
        !ignite::validation::IsFiniteInRange(state->fov, 1.0f, 179.0f) ||
        !ignite::validation::IsFiniteInRange(state->nearPlane, 0.0001f, 10000.0f) ||
        !ignite::validation::IsFiniteFloat(state->farPlane) ||
        state->farPlane <= state->nearPlane ||
        !ignite::validation::IsFiniteInRange(state->orthoSize, 0.01f, 100000.0f) ||
        !ignite::validation::IsFiniteInRange(state->distance, 0.001f, 1000000.0f) ||
        (state->projectionType != static_cast<int32_t>(ignite::ProjectionType::Perspective) &&
         state->projectionType != static_cast<int32_t>(ignite::ProjectionType::Orthographic)))
    {
        SetLastError("Invalid camera state values.");
        return false;
    }

    auto *host = s_EmbeddedApp->GetEditorHostLayer();
    auto &cam = host->GetEditorCamera();
    cam.position = glm::vec3(state->translation[0], state->translation[1], state->translation[2]);
    cam.yaw = state->yaw;
    cam.pitch = state->pitch;
    cam.fov = state->fov;
    cam.farPlane = state->farPlane;
    cam.nearPlane = state->nearPlane;
    cam.orthoSize = state->orthoSize;
    cam.SetDistance(state->distance);
    cam.SetTarget(glm::vec3(state->focusTarget[0], state->focusTarget[1], state->focusTarget[2]));
    cam.projectionType = static_cast<ignite::ProjectionType>(state->projectionType);
    cam.UpdateCameraPosition(0.0f);
    cam.UpdateView();
    return true;
}

IGN_API bool Ignite_SceneRenderer_GetDebugFlags(bool *showBoundingBox, bool *showPhysicsCollider, bool *showEntityNames)
{
    if (!s_EmbeddedApp || !s_EmbeddedApp->GetEditorHostLayer())
        return false;
    auto sr = s_EmbeddedApp->GetEditorHostLayer()->GetSceneRenderer();
    if (!sr)
        return false;
    if (showBoundingBox) *showBoundingBox = sr->sceneRenderSettings.showBoundingBox;
    if (showPhysicsCollider) *showPhysicsCollider = sr->sceneRenderSettings.showPhysicsCollider;
    if (showEntityNames) *showEntityNames = sr->sceneRenderSettings.showEntityNames;
    return true;
}

IGN_API bool Ignite_SceneRenderer_SetDebugFlags(bool showBoundingBox, bool showPhysicsCollider, bool showEntityNames)
{
    if (!s_EmbeddedApp || !s_EmbeddedApp->GetEditorHostLayer())
        return false;
    auto sr = s_EmbeddedApp->GetEditorHostLayer()->GetSceneRenderer();
    if (!sr)
        return false;
    sr->sceneRenderSettings.showBoundingBox = showBoundingBox;
    sr->sceneRenderSettings.showPhysicsCollider = showPhysicsCollider;
    sr->sceneRenderSettings.showEntityNames = showEntityNames;
    return true;
}

IGN_API bool Ignite_AIDebug_GetFlags(IgniteAIDebugFlags *outFlags)
{
    if (!outFlags || !s_EmbeddedApp || !s_EmbeddedApp->GetEditorHostLayer())
        return false;
    auto sr = s_EmbeddedApp->GetEditorHostLayer()->GetSceneRenderer();
    if (!sr)
        return false;
    outFlags->showNavMesh = sr->sceneRenderSettings.showNavMesh ? 1 : 0;
    outFlags->showCrowdVelocities = sr->sceneRenderSettings.showCrowdVelocities ? 1 : 0;
    outFlags->showBTLabels = sr->sceneRenderSettings.showBTLabels ? 1 : 0;
    outFlags->showPerceptionCones = sr->sceneRenderSettings.showPerceptionCones ? 1 : 0;
    outFlags->showIKTargets = sr->sceneRenderSettings.showIKTargets ? 1 : 0;
    outFlags->showRagdollColliders = sr->sceneRenderSettings.showRagdollColliders ? 1 : 0;
    outFlags->showSkeletons = sr->sceneRenderSettings.showSkeletons ? 1 : 0;
    outFlags->_pad = 0;
    return true;
}

IGN_API bool Ignite_AIDebug_SetFlags(const IgniteAIDebugFlags *flags)
{
    if (!flags || !s_EmbeddedApp || !s_EmbeddedApp->GetEditorHostLayer())
        return false;
    auto sr = s_EmbeddedApp->GetEditorHostLayer()->GetSceneRenderer();
    if (!sr)
        return false;
    sr->sceneRenderSettings.showNavMesh = (flags->showNavMesh != 0);
    sr->sceneRenderSettings.showCrowdVelocities = (flags->showCrowdVelocities != 0);
    sr->sceneRenderSettings.showBTLabels = (flags->showBTLabels != 0);
    sr->sceneRenderSettings.showPerceptionCones = (flags->showPerceptionCones != 0);
    sr->sceneRenderSettings.showIKTargets = (flags->showIKTargets != 0);
    sr->sceneRenderSettings.showRagdollColliders = (flags->showRagdollColliders != 0);
    sr->sceneRenderSettings.showSkeletons = (flags->showSkeletons != 0);
    return true;
}

IGN_API float Ignite_Scene_GetTimeScale()
{
    Ref<ignite::Scene> scene = helper::GetActiveScene();
    return scene ? scene->GetTimeScale() : 1.0f;
}

IGN_API bool Ignite_Scene_SetTimeScale(float scale)
{
    Ref<ignite::Scene> scene = helper::GetActiveScene();
    if (!scene)
        return false;
    scene->SetTimeScale(scale);
    return true;
}

IGN_API bool Ignite_GameSettings_Load()
{
    if (!s_EmbeddedApp || !s_EmbeddedApp->GetEditorHostLayer())
        return false;
    return s_EmbeddedApp->GetEditorHostLayer()->LoadGameSettings();
}

IGN_API bool Ignite_GameSettings_Save()
{
    if (!s_EmbeddedApp || !s_EmbeddedApp->GetEditorHostLayer())
        return false;
    return s_EmbeddedApp->GetEditorHostLayer()->SaveGameSettings();
}

// ======================================
// Viewport & Picking API
// ======================================

IGN_API uint64_t Ignite_Viewport_PickEntity(float mouseX, float mouseY, uint32_t viewportWidth, uint32_t viewportHeight, bool isDoubleClick, bool isShiftDown)
{
    if (s_EmbeddedApp)
    {
        const auto uuid = static_cast<uint64_t>(s_EmbeddedApp->PickEntity(mouseX, mouseY,
            viewportWidth, viewportHeight, isDoubleClick, isShiftDown));
        return uuid;
    }
    return 0;
}

IGN_API void Ignite_Viewport_SelectSingleEntityFromViewport(uint64_t uuid)
{
    if (s_EmbeddedApp)
        s_EmbeddedApp->SelectSingleEntityFromViewport(uuid);
}

IGN_API void Ignite_Viewport_SyncSingleSelection(uint64_t uuid)
{
    if (s_EmbeddedApp)
        s_EmbeddedApp->SyncSingleSelection(uuid);
}

IGN_API void Ignite_Viewport_AddEntityToSelectionFromViewport(uint64_t uuid)
{
    if (s_EmbeddedApp)
        s_EmbeddedApp->AddEntityToSelectionFromViewport(uuid);
}

IGN_API void Ignite_Viewport_DeselectEntityFromViewport(uint64_t uuid)
{
    if (s_EmbeddedApp)
        s_EmbeddedApp->DeselectEntityFromViewport(uuid);
}

IGN_API bool Ignite_Viewport_IsEntitySelected(uint64_t uuid)
{
    if (s_EmbeddedApp)
        return s_EmbeddedApp->IsEntitySelected(uuid);
    return false;
}

IGN_API void Ignite_Viewport_SyncSelectedEntities(const uint64_t *uuids, uint32_t count)
{
    if (s_EmbeddedApp)
        s_EmbeddedApp->SyncSelectedEntities(uuids, count);
}

IGN_API uint32_t Ignite_Viewport_GetSelectedEntities(uint64_t *outUuids, uint32_t maxCount)
{
    if (s_EmbeddedApp)
        return s_EmbeddedApp->GetSelectedEntities(outUuids, maxCount);
    return 0;
}

IGN_API uint32_t Ignite_Viewport_GetSelectedEntityCount()
{
    if (s_EmbeddedApp)
        return s_EmbeddedApp->GetSelectedEntityCount();
    return 0;
}

IGN_API void Ignite_Viewport_ClearSelectionFromViewport()
{
    if (s_EmbeddedApp)
        s_EmbeddedApp->ClearSelectionFromViewport();
}

IGN_API void Ignite_Viewport_SyncClearSelection()
{
    if (s_EmbeddedApp)
        s_EmbeddedApp->SyncClearSelection();
}

IGN_API uint64_t Ignite_Viewport_GetSelectedEntity()
{
    if (s_EmbeddedApp)
        return s_EmbeddedApp->GetSelectedEntity();
    return 0;
}

IGN_API void Ignite_Viewport_SetExternalSelectionManaged(bool enabled)
{
    if (s_EmbeddedApp && s_EmbeddedApp->GetEditorHostLayer())
        s_EmbeddedApp->GetEditorHostLayer()->SetExternalSelectionManaged(enabled);
}

IGN_API void Ignite_Viewport_SetEntitySelectedCallback(IgniteEntitySelectedCallback callback)
{
    if (s_EmbeddedApp)
        s_EmbeddedApp->SetEntitySelectedCallback(callback);
}

// ======================================
// Viewport Gizmo & Snapping API
// ======================================

IGN_API void Ignite_Viewport_SetGizmoOperation(int op)
{
    if (s_EmbeddedApp)
        s_EmbeddedApp->SetGizmoOperation(op);
}

IGN_API int Ignite_Viewport_GetGizmoOperation()
{
    if (s_EmbeddedApp)
        return s_EmbeddedApp->GetGizmoOperation();
    return -1;
}

IGN_API void Ignite_Viewport_CycleGizmoOperation()
{
    if (s_EmbeddedApp)
        s_EmbeddedApp->CycleGizmoOperation();
}

IGN_API void Ignite_Viewport_SetGizmoMode(int mode)
{
    if (s_EmbeddedApp)
        s_EmbeddedApp->SetGizmoMode(mode);
}

IGN_API int Ignite_Viewport_GetGizmoMode()
{
    if (s_EmbeddedApp)
        return s_EmbeddedApp->GetGizmoMode();
    return 0;
}

IGN_API void Ignite_Viewport_SetSnapEnabled(bool enabled)
{
    if (s_EmbeddedApp)
        s_EmbeddedApp->SetSnapEnabled(enabled);
}

IGN_API bool Ignite_Viewport_GetSnapEnabled()
{
    if (s_EmbeddedApp)
        return s_EmbeddedApp->GetSnapEnabled();
    return false;
}

IGN_API void Ignite_Viewport_SetSnapValue(int op, float value)
{
    if (s_EmbeddedApp)
        s_EmbeddedApp->SetSnapValue(op, value);
}

IGN_API float Ignite_Viewport_GetSnapValue(int op)
{
    if (s_EmbeddedApp)
        return s_EmbeddedApp->GetSnapValue(op);
    return 0.0f;
}

using IgniteGizmoOperationChangedCallback = void (*)(int op);
IGN_API void Ignite_Viewport_SetGizmoOperationChangedCallback(IgniteGizmoOperationChangedCallback callback)
{
    if (s_EmbeddedApp)
        s_EmbeddedApp->SetGizmoOperationChangedCallback(callback);
}

IGN_API bool Ignite_Viewport_IsGizmoBeingUsed()
{
    if (s_EmbeddedApp && s_EmbeddedApp->GetEditorHostLayer())
        return s_EmbeddedApp->GetEditorHostLayer()->IsGizmoBeingUsed();
    return false;
}

// ======================================
// Scene API
// ======================================

IGN_API uint64_t Ignite_Scene_GetRevision()
{
    return ignite::EditorHostLayer::GetSceneRevision();
}

IGN_API const char *Ignite_Scene_DeserializeHierarchyJson(const char *filepath)
{
    ClearLastError();
    if (!filepath || !*filepath)
    {
        SetLastError("Scene filepath is empty.");
        return "[]";
    }

    const std::filesystem::path scenePath(filepath);
    if (!ignite::validation::HasAllowedExtension(scenePath, { ".ixscene" }))
    {
        SetLastError("Invalid scene file extension. Expected .ixscene.");
        return "[]";
    }

    s_SceneHierarchyBuffer = ignite::SceneSerializer::DeserializeHierarchyJson(scenePath);
    return s_SceneHierarchyBuffer.c_str();
}

IGN_API const char *Ignite_Scene_GetActiveHierarchyJson()
{
    if (Ref<ignite::Project> active = ignite::Project::GetActive())
    {
        Ref<ignite::Scene> scene = active->LockActiveScene();
        if (scene)
        {
            s_SceneHierarchyBuffer = ignite::SceneSerializer::GetSceneHierarchyJson(scene.get());
            return s_SceneHierarchyBuffer.c_str();
        }
    }
    return "[]";
}

IGN_API bool Ignite_Scene_New()
{
    ClearLastError();
    if (!s_EmbeddedApp)
    {
        SetLastError("Engine is not initialized.");
        return false;
    }
    return s_EmbeddedApp->SceneNew();
}

IGN_API bool Ignite_Scene_Open(const char *filepath)
{
    ClearLastError();
    if (!s_EmbeddedApp)
    {
        SetLastError("Engine is not initialized.");
        return false;
    }
    if (!filepath || !*filepath)
    {
        SetLastError("Scene filepath is empty.");
        return false;
    }
    const std::filesystem::path scenePath(filepath);
    if (!ignite::validation::HasAllowedExtension(scenePath, { ".ixscene" }))
    {
        SetLastError("Invalid scene file extension. Expected .ixscene.");
        return false;
    }
    std::error_code ec;
    if (!std::filesystem::exists(scenePath, ec) || !std::filesystem::is_regular_file(scenePath, ec))
    {
        SetLastError("Scene file does not exist.");
        return false;
    }
    return s_EmbeddedApp->SceneOpen(scenePath);
}

IGN_API bool Ignite_Scene_Save()
{
    ClearLastError();
    if (!s_EmbeddedApp)
    {
        SetLastError("Engine is not initialized.");
        return false;
    }
    return s_EmbeddedApp->SceneSave();
}

IGN_API bool Ignite_Scene_SaveAs(const char *filepath)
{
    ClearLastError();
    if (!s_EmbeddedApp)
    {
        SetLastError("Engine is not initialized.");
        return false;
    }
    if (!filepath || !*filepath)
    {
        SetLastError("Scene save filepath is empty.");
        return false;
    }
    const std::filesystem::path scenePath(filepath);
    if (scenePath.has_extension() && !ignite::validation::HasAllowedExtension(scenePath, { ".ixscene" }))
    {
        SetLastError("Invalid scene file extension. Expected .ixscene.");
        return false;
    }
    return s_EmbeddedApp->SceneSave(scenePath);
}

IGN_API uint64_t Ignite_Scene_GetCurrentHandle()
{
    if (s_EmbeddedApp)
        return s_EmbeddedApp->GetCurrentSceneHandle();
    return 0;
}

IGN_API uint64_t Ignite_Scene_GetActiveHandle()
{
    if (s_EmbeddedApp)
        return s_EmbeddedApp->GetActiveSceneHandle();
    return 0;
}

IGN_API const char *Ignite_Scene_GetFilePath()
{
    if (s_EmbeddedApp)
    {
        s_SceneFilePathBuffer = s_EmbeddedApp->GetCurrentSceneFilePath().generic_string();
        return s_SceneFilePathBuffer.c_str();
    }
    return "";
}

IGN_API bool Ignite_Scene_IsSaved()
{
    if (s_EmbeddedApp)
        return s_EmbeddedApp->IsCurrentSceneSaved();
    return false;
}

// ======================================
// Entity & Component API
// ======================================

IGN_API uint64_t Ignite_Entity_Create(const char *name, uint64_t parentUuid)
{
    Ref<ignite::Project> active = ignite::Project::GetActive();
    if (!active)
        return 0;

    Ref<ignite::Scene> scene = active->LockActiveScene();
    if (!scene)
        return 0;

    std::string entityName = (name && strlen(name) > 0) ? name : "Empty Entity";
    ignite::Entity newEntity = ignite::SceneManager::CreateEmptyEntity(scene.get(), entityName);
    if (!newEntity)
        return 0;

    if (parentUuid != 0)
    {
        ignite::Entity parent = ignite::SceneManager::GetEntity(scene.get(), ignite::UUID(parentUuid));
        if (parent)
        {
            ignite::SceneManager::AddChild(scene.get(), parent, newEntity);
        }
    }

    scene->SetDirtyFlag(true);
    ignite::EditorHostLayer::BumpSceneRevision();
    return static_cast<uint64_t>(newEntity.GetUUID());
}

IGN_API bool Ignite_Entity_Delete(uint64_t uuid)
{
    return Ignite_Entity_DeleteBatch(&uuid, 1);
}

/// Deletes each selected subtree once and records the entire batch as one undo step.
IGN_API bool Ignite_Entity_DeleteBatch(const uint64_t *uuids, uint32_t count)
{
    Ref<ignite::Scene> scene = helper::GetActiveScene();
    const std::vector<ignite::UUID> roots = helper::FilterSelectedRoots(scene.get(), uuids, count);
    if (!scene || roots.empty())
        return false;

    if (scene->IsRunning())
    {
        for (ignite::UUID uuid : roots)
            ignite::SceneManager::DestroyEntity(scene.get(), uuid);
    }
    else
    {
        ignite::ScopedCommandTransaction transaction(roots.size() > 1 ? "Delete Entities" : "Delete Entity");
        for (ignite::UUID uuid : roots)
        {
            ignite::Entity entity = ignite::SceneManager::GetEntity(scene.get(), uuid);
            if (entity.IsValid())
                ignite::CommandManager::ExecuteCommand(CreateScope<ignite::EntityDestroyCommand>(scene.get(), entity));
        }
        transaction.Commit();
    }

    scene->UpdateTransforms(0.0f);
    scene->SetDirtyFlag(true);
    ignite::EditorHostLayer::BumpSceneRevision();
    return true;
}

IGN_API bool Ignite_Entity_Rename(uint64_t uuid, const char *newName)
{
    if (!newName || !*newName)
    {
        SetLastError("Entity name cannot be empty.");
        return false;
    }

    std::string_view nameView(newName);
    if (nameView.find_first_not_of(" \t\r\n") == std::string_view::npos)
    {
        SetLastError("Entity name cannot be whitespace only.");
        return false;
    }

    Ref<ignite::Project> active = ignite::Project::GetActive();
    if (!active)
        return false;

    Ref<ignite::Scene> scene = active->LockActiveScene();
    if (!scene)
        return false;

    ignite::Entity entity = ignite::SceneManager::GetEntity(scene.get(), ignite::UUID(uuid));
    if (!entity)
        return false;

    ignite::SceneManager::RenameEntity(scene.get(), entity, newName);
    scene->SetDirtyFlag(true);
    ignite::EditorHostLayer::BumpSceneRevision();
    return true;
}

IGN_API bool Ignite_Entity_Reparent(uint64_t entityUuid, uint64_t newParentUuid)
{
    Ref<ignite::Project> active = ignite::Project::GetActive();
    if (!active)
        return false;

    Ref<ignite::Scene> scene = active->LockActiveScene();
    if (!scene)
        return false;

    ignite::Entity entity = ignite::SceneManager::GetEntity(scene.get(), ignite::UUID(entityUuid));
    if (!entity)
        return false;

    if (newParentUuid == 0)
    {
        auto &idComp = entity.GetComponent<ignite::IDComponent>();
        if (idComp.parent != ignite::UUID(0))
        {
            ignite::Entity oldParent = ignite::SceneManager::GetEntity(scene.get(), idComp.parent);
            if (oldParent)
            {
                oldParent.GetComponent<ignite::IDComponent>().RemoveChild(idComp.uuid);
            }
            idComp.parent = ignite::UUID(0);
        }
        // Keep top-level ordering consistent with SceneHierarchy panel.
        if (std::find(scene->rootEntityOrder.begin(), scene->rootEntityOrder.end(), idComp.uuid) == scene->rootEntityOrder.end())
        {
            scene->rootEntityOrder.push_back(idComp.uuid);
        }
        scene->UpdateTransforms(0.0f);
        scene->SetDirtyFlag(true);
        ignite::EditorHostLayer::BumpSceneRevision();
        return true;
    }
    else
    {
        ignite::Entity newParent = ignite::SceneManager::GetEntity(scene.get(), ignite::UUID(newParentUuid));
        if (!newParent)
            return false;

        bool success = ignite::SceneManager::AddChild(scene.get(), newParent, entity);
        if (success)
        {
            scene->UpdateTransforms(0.0f);
            scene->SetDirtyFlag(true);
            ignite::EditorHostLayer::BumpSceneRevision();
        }
        return success;
    }
}

IGN_API uint64_t Ignite_Entity_Duplicate(uint64_t uuid)
{
    uint64_t duplicate = 0;
    return Ignite_Entity_DuplicateBatch(&uuid, 1, &duplicate, 1) == 1 ? duplicate : 0;
}

/// Duplicates selected hierarchy roots with native UUID allocation and one history transaction.
IGN_API uint32_t Ignite_Entity_DuplicateBatch(const uint64_t *uuids, uint32_t count, uint64_t *outUuids, uint32_t outCapacity)
{
    Ref<ignite::Scene> scene = helper::GetActiveScene();
    const std::vector<ignite::UUID> roots = helper::FilterSelectedRoots(scene.get(), uuids, count);
    if (!scene || roots.empty() || !outUuids || outCapacity < roots.size())
        return 0;

    uint32_t createdCount = 0;
    ignite::ScopedCommandTransaction transaction(roots.size() > 1 ? "Duplicate Entities" : "Duplicate Entity");
    for (ignite::UUID uuid : roots)
    {
        ignite::Entity entity = ignite::SceneManager::GetEntity(scene.get(), uuid);
        if (!entity.IsValid())
            continue;
        ignite::Entity duplicate = ignite::SceneManager::DuplicateEntity(scene.get(), entity, true, true);
        if (duplicate.IsValid())
            outUuids[createdCount++] = static_cast<uint64_t>(duplicate.GetUUID());
    }
    transaction.Commit();

    if (createdCount > 0)
    {
        scene->UpdateTransforms(0.0f);
        scene->SetDirtyFlag(true);
        ignite::EditorHostLayer::BumpSceneRevision();
    }
    return createdCount;
}

IGN_API bool Ignite_Entity_SetActive(uint64_t uuid, bool active)
{
    Ref<ignite::Project> activeProject = ignite::Project::GetActive();
    if (!activeProject)
        return false;

    Ref<ignite::Scene> scene = activeProject->LockActiveScene();
    if (!scene)
        return false;

    ignite::Entity entity = ignite::SceneManager::GetEntity(scene.get(), ignite::UUID(uuid));
    if (!entity)
        return false;

    if (entity.HasComponent<ignite::RenderingComponent>())
    {
        entity.GetComponent<ignite::RenderingComponent>().visible = active;
    }
    else
    {
        auto &rc = entity.AddComponent<ignite::RenderingComponent>();
        rc.visible = active;
    }

    scene->SetDirtyFlag(true);
    ignite::EditorHostLayer::BumpSceneRevision();
    return true;
}

IGN_API bool Ignite_Entity_SetTransform(uint64_t uuid, float px, float py, float pz, float rx, float ry, float rz, float sx, float sy, float sz)
{
    Ref<ignite::Project> active = ignite::Project::GetActive();
    if (!active)
        return false;

    Ref<ignite::Scene> scene = active->LockActiveScene();
    if (!scene)
        return false;

    ignite::Entity entity = ignite::SceneManager::GetEntity(scene.get(), ignite::UUID(uuid));
    if (!entity || !entity.HasComponent<ignite::TransformComponent>())
        return false;

    auto &tc = entity.GetComponent<ignite::TransformComponent>();
    tc.local.translation = glm::vec3(px, py, pz);
    tc.local.rotation = glm::quat(glm::radians(glm::vec3(rx, ry, rz)));
    tc.local.scale = glm::vec3(sx, sy, sz);

    scene->UpdateTransforms(0.0f);
    scene->SetDirtyFlag(true);
    ignite::EditorHostLayer::BumpSceneRevision();
    return true;
}

IGN_API bool Ignite_Entity_SetSpriteColor(uint64_t uuid, float r, float g, float b, float a)
{
    Ref<ignite::Project> active = ignite::Project::GetActive();
    if (!active)
        return false;

    Ref<ignite::Scene> scene = active->LockActiveScene();
    if (!scene)
        return false;

    ignite::Entity entity = ignite::SceneManager::GetEntity(scene.get(), ignite::UUID(uuid));
    if (!entity)
        return false;

    if (entity.HasComponent<ignite::Sprite2DComponent>())
    {
        auto &sprite = entity.GetComponent<ignite::Sprite2DComponent>();
        sprite.color = glm::vec4(r, g, b, a);
        scene->SetDirtyFlag(true);
        return true;
    }
    if (entity.HasComponent<ignite::Circle2DComponent>())
    {
        auto &circle = entity.GetComponent<ignite::Circle2DComponent>();
        circle.color = glm::vec4(r, g, b, a);
        scene->SetDirtyFlag(true);
        return true;
    }

    return false;
}

IGN_API bool Ignite_Entity_AddComponent(uint64_t uuid, int componentType)
{
    Ref<ignite::Project> active = ignite::Project::GetActive();
    if (!active)
        return false;

    Ref<ignite::Scene> scene = active->LockActiveScene();
    if (!scene)
        return false;

    ignite::Entity entity = ignite::SceneManager::GetEntity(scene.get(), ignite::UUID(uuid));
    if (!entity)
        return false;

    bool added = false;
    switch (componentType)
    {
    case ignite::CompType_Rendering:
        if (!entity.HasComponent<ignite::RenderingComponent>())
        {
            entity.AddComponent<ignite::RenderingComponent>();
            added = true;
        }
        break;
    case ignite::CompType_Arrow:
        if (!entity.HasComponent<ignite::ArrowComponent>())
        {
            entity.AddComponent<ignite::ArrowComponent>();
            added = true;
        }
        break;
    case ignite::CompType_Camera:
        if (!entity.HasComponent<ignite::CameraComponent>())
        {
            entity.AddComponent<ignite::CameraComponent>();
            added = true;
        }
        break;
    case ignite::CompType_Widget:
        if (!entity.HasComponent<ignite::WidgetComponent>())
        {
            entity.AddComponent<ignite::WidgetComponent>();
            added = true;
        }
        break;
    case ignite::CompType_Sprite2D:
        if (!entity.HasComponent<ignite::Sprite2DComponent>())
        {
            entity.AddComponent<ignite::Sprite2DComponent>();
            added = true;
        }
        break;
    case ignite::CompType_Circle2D:
        if (!entity.HasComponent<ignite::Circle2DComponent>())
        {
            entity.AddComponent<ignite::Circle2DComponent>();
            added = true;
        }
        break;
    case ignite::CompType_PointLight2D:
        if (!entity.HasComponent<ignite::PointLight2DComponent>())
        {
            entity.AddComponent<ignite::PointLight2DComponent>();
            added = true;
        }
        break;
    case ignite::CompType_Text:
        if (!entity.HasComponent<ignite::TextComponent>())
        {
            entity.AddComponent<ignite::TextComponent>();
            added = true;
        }
        break;
    case ignite::CompType_SkeletalMesh:
        if (!entity.HasComponent<ignite::SkeletalMeshComponent>())
        {
            entity.AddComponent<ignite::SkeletalMeshComponent>();
            added = true;
        }
        break;
    case ignite::CompType_StaticMesh:
        if (!entity.HasComponent<ignite::StaticMeshComponent>())
        {
            entity.AddComponent<ignite::StaticMeshComponent>();
            added = true;
        }
        break;
    case ignite::CompType_DirectionalLight:
        if (!entity.HasComponent<ignite::DirectionalLightComponent>())
        {
            entity.AddComponent<ignite::DirectionalLightComponent>();
            added = true;
        }
        break;
    case ignite::CompType_BoxCollider2D:
        if (!entity.HasComponent<ignite::BoxCollider2DComponent>())
        {
            entity.AddComponent<ignite::BoxCollider2DComponent>();
            added = true;
        }
        break;
    case ignite::CompType_CircleCollider2D:
        if (!entity.HasComponent<ignite::CircleCollider2DComponent>())
        {
            entity.AddComponent<ignite::CircleCollider2DComponent>();
            added = true;
        }
        break;
    case ignite::CompType_Rigidbody2D:
        if (!entity.HasComponent<ignite::Rigidbody2DComponent>())
        {
            entity.AddComponent<ignite::Rigidbody2DComponent>();
            added = true;
        }
        break;
    case ignite::CompType_Rigidbody:
        if (!entity.HasComponent<ignite::RigidbodyComponent>()) { entity.AddComponent<ignite::RigidbodyComponent>(); added = true; }
        break;
    case ignite::CompType_PlaneCollider:
        if (!entity.HasComponent<ignite::PlaneColliderComponent>()) { entity.AddComponent<ignite::PlaneColliderComponent>(); added = true; }
        break;
    case ignite::CompType_BoxCollider:
        if (!entity.HasComponent<ignite::BoxColliderComponent>()) { entity.AddComponent<ignite::BoxColliderComponent>(); added = true; }
        break;
    case ignite::CompType_SphereCollider:
        if (!entity.HasComponent<ignite::SphereColliderComponent>()) { entity.AddComponent<ignite::SphereColliderComponent>(); added = true; }
        break;
    case ignite::CompType_CapsuleCollider:
        if (!entity.HasComponent<ignite::CapsuleColliderComponent>()) { entity.AddComponent<ignite::CapsuleColliderComponent>(); added = true; }
        break;
    case ignite::CompType_MeshCollider:
        if (!entity.HasComponent<ignite::MeshColliderComponent>()) { entity.AddComponent<ignite::MeshColliderComponent>(); added = true; }
        break;
    case ignite::CompType_AudioSource:
        if (!entity.HasComponent<ignite::AudioSourceComponent>()) { entity.AddComponent<ignite::AudioSourceComponent>(); added = true; }
        break;
    case ignite::CompType_Script:
        if (!entity.HasComponent<ignite::ScriptComponent>()) { entity.AddComponent<ignite::ScriptComponent>(); added = true; }
        break;
    case ignite::CompType_WorldEnvironment:
        if (!entity.HasComponent<ignite::WorldEnvironment>()) { entity.AddComponent<ignite::WorldEnvironment>(); added = true; }
        break;
    case ignite::CompType_Animator2D:
        if (!entity.HasComponent<ignite::Animator2DComponent>()) { entity.AddComponent<ignite::Animator2DComponent>(); added = true; }
        break;
    case ignite::CompType_PointLight:
        if (!entity.HasComponent<ignite::PointLightComponent>()) { entity.AddComponent<ignite::PointLightComponent>(); added = true; }
        break;
    case ignite::CompType_SpotLight:
        if (!entity.HasComponent<ignite::SpotLightComponent>()) { entity.AddComponent<ignite::SpotLightComponent>(); added = true; }
        break;
    case ignite::CompType_CharacterController:
        if (!entity.HasComponent<ignite::CharacterControllerComponent>()) { entity.AddComponent<ignite::CharacterControllerComponent>(); added = true; }
        break;
    case ignite::CompType_Terrain:
        if (!entity.HasComponent<ignite::TerrainComponent>()) { entity.AddComponent<ignite::TerrainComponent>(); added = true; }
        break;
    case ignite::CompType_HeightFieldCollider:
        if (!entity.HasComponent<ignite::HeightFieldColliderComponent>()) { entity.AddComponent<ignite::HeightFieldColliderComponent>(); added = true; }
        break;
    case ignite::CompType_Prefab:
        if (!entity.HasComponent<ignite::PrefabComponent>()) { entity.AddComponent<ignite::PrefabComponent>(); added = true; }
        break;
    case ignite::CompType_ParticleSystem:
        if (!entity.HasComponent<ignite::ParticleSystemComponent>()) { entity.AddComponent<ignite::ParticleSystemComponent>(); added = true; }
        break;
    case ignite::CompType_PhysicsJoint:
        if (!entity.HasComponent<ignite::PhysicsJointComponent>()) { entity.AddComponent<ignite::PhysicsJointComponent>(); added = true; }
        break;
    case ignite::CompType_NetworkIdentity:
        if (!entity.HasComponent<ignite::NetworkIdentityComponent>()) { entity.AddComponent<ignite::NetworkIdentityComponent>(); added = true; }
        break;
    case ignite::CompType_LuaScript:
        if (!entity.HasComponent<ignite::LuaScriptComponent>()) { entity.AddComponent<ignite::LuaScriptComponent>(); added = true; }
        break;
    case ignite::CompType_IrradianceVolume:
        if (!entity.HasComponent<ignite::IrradianceVolumeComponent>()) { entity.AddComponent<ignite::IrradianceVolumeComponent>(); added = true; }
        break;
    case ignite::CompType_ReflectionProbe:
        if (!entity.HasComponent<ignite::ReflectionProbeComponent>()) { entity.AddComponent<ignite::ReflectionProbeComponent>(); added = true; }
        break;
    case ignite::CompType_AudioListener:
        if (!entity.HasComponent<ignite::AudioListenerComponent>()) { entity.AddComponent<ignite::AudioListenerComponent>(); added = true; }
        break;
    case ignite::CompType_Vehicle:
        if (!entity.HasComponent<ignite::VehicleComponent>()) { entity.AddComponent<ignite::VehicleComponent>(); added = true; }
        break;
    case ignite::CompType_Ragdoll:
        if (!entity.HasComponent<ignite::RagdollComponent>()) { entity.AddComponent<ignite::RagdollComponent>(); added = true; }
        break;
    case ignite::CompType_NavMesh:
        if (!entity.HasComponent<ignite::NavMeshComponent>()) { entity.AddComponent<ignite::NavMeshComponent>(); added = true; }
        break;
    case ignite::CompType_NavAgent:
        if (!entity.HasComponent<ignite::NavAgentComponent>())
        {
            entity.AddComponent<ignite::NavAgentComponent>();
            added = true;
        }
        break;
    case ignite::CompType_BehaviorTree:
        if (!entity.HasComponent<ignite::BehaviorTreeComponent>())
        {
            entity.AddComponent<ignite::BehaviorTreeComponent>();
            added = true;
        }
        break;
    case ignite::CompType_Decal:
        if (!entity.HasComponent<ignite::DecalComponent>())
        {
            entity.AddComponent<ignite::DecalComponent>();
            added = true;
        }
        break;
    case ignite::CompType_VirtualCamera:
        if (!entity.HasComponent<ignite::VirtualCameraComponent>()) { entity.AddComponent<ignite::VirtualCameraComponent>(); added = true; }
        break;
    case ignite::CompType_SpringArm:
        if (!entity.HasComponent<ignite::SpringArmComponent>()) { entity.AddComponent<ignite::SpringArmComponent>(); added = true; }
        break;
    case ignite::CompType_TimeDilation:
        if (!entity.HasComponent<ignite::TimeDilationComponent>()) { entity.AddComponent<ignite::TimeDilationComponent>(); added = true; }
        break;
    case ignite::CompType_GameplayTag:
        if (!entity.HasComponent<ignite::GameplayTagComponent>()) { entity.AddComponent<ignite::GameplayTagComponent>(); added = true; }
        break;
    case ignite::CompType_VfxEffect:
        if (!entity.HasComponent<ignite::VfxEffectComponent>()) { entity.AddComponent<ignite::VfxEffectComponent>(); added = true; }
        break;
    case ignite::CompType_TrailRenderer:
        if (!entity.HasComponent<ignite::TrailRendererComponent>()) { entity.AddComponent<ignite::TrailRendererComponent>(); added = true; }
        break;
    case ignite::CompType_AudioReverbZone:
        if (!entity.HasComponent<ignite::AudioReverbZoneComponent>()) { entity.AddComponent<ignite::AudioReverbZoneComponent>(); added = true; }
        break;
    case ignite::CompType_SaveableEntity:
        if (!entity.HasComponent<ignite::SaveableEntityComponent>()) { entity.AddComponent<ignite::SaveableEntityComponent>(); added = true; }
        break;
    case ignite::CompType_StreamingVolume:
        if (!entity.HasComponent<ignite::StreamingVolumeComponent>()) { entity.AddComponent<ignite::StreamingVolumeComponent>(); added = true; }
        break;
    default:
        return false;
    }

    if (!added)
        return false;

    scene->SetDirtyFlag(true);
    ignite::EditorHostLayer::BumpSceneRevision();
    return true;
}

IGN_API bool Ignite_Entity_RemoveComponent(uint64_t uuid, int componentType)
{
    Ref<ignite::Project> active = ignite::Project::GetActive();
    if (!active)
        return false;

    Ref<ignite::Scene> scene = active->LockActiveScene();
    if (!scene)
        return false;

    ignite::Entity entity = ignite::SceneManager::GetEntity(scene.get(), ignite::UUID(uuid));
    if (!entity)
        return false;

    bool removed = false;
    switch (componentType)
    {
    case ignite::CompType_Rendering:
        if (entity.HasComponent<ignite::RenderingComponent>()) { entity.RemoveComponent<ignite::RenderingComponent>(); removed = true; }
        break;
    case ignite::CompType_Arrow:
        if (entity.HasComponent<ignite::ArrowComponent>()) { entity.RemoveComponent<ignite::ArrowComponent>(); removed = true; }
        break;
    case ignite::CompType_Camera:
        if (entity.HasComponent<ignite::CameraComponent>()) { entity.RemoveComponent<ignite::CameraComponent>(); removed = true; }
        break;
    case ignite::CompType_Widget:
        if (entity.HasComponent<ignite::WidgetComponent>()) { entity.RemoveComponent<ignite::WidgetComponent>(); removed = true; }
        break;
    case ignite::CompType_Sprite2D:
        if (entity.HasComponent<ignite::Sprite2DComponent>()) { entity.RemoveComponent<ignite::Sprite2DComponent>(); removed = true; }
        break;
    case ignite::CompType_Circle2D:
        if (entity.HasComponent<ignite::Circle2DComponent>()) { entity.RemoveComponent<ignite::Circle2DComponent>(); removed = true; }
        break;
    case ignite::CompType_PointLight2D:
        if (entity.HasComponent<ignite::PointLight2DComponent>()) { entity.RemoveComponent<ignite::PointLight2DComponent>(); removed = true; }
        break;
    case ignite::CompType_Text:
        if (entity.HasComponent<ignite::TextComponent>()) { entity.RemoveComponent<ignite::TextComponent>(); removed = true; }
        break;
    case ignite::CompType_SkeletalMesh:
        if (entity.HasComponent<ignite::SkeletalMeshComponent>()) { entity.RemoveComponent<ignite::SkeletalMeshComponent>(); removed = true; }
        break;
    case ignite::CompType_StaticMesh:
        if (entity.HasComponent<ignite::StaticMeshComponent>()) { entity.RemoveComponent<ignite::StaticMeshComponent>(); removed = true; }
        break;
    case ignite::CompType_DirectionalLight:
        if (entity.HasComponent<ignite::DirectionalLightComponent>()) { entity.RemoveComponent<ignite::DirectionalLightComponent>(); removed = true; }
        break;
    case ignite::CompType_BoxCollider2D:
        if (entity.HasComponent<ignite::BoxCollider2DComponent>()) { entity.RemoveComponent<ignite::BoxCollider2DComponent>(); removed = true; }
        break;
    case ignite::CompType_CircleCollider2D:
        if (entity.HasComponent<ignite::CircleCollider2DComponent>()) { entity.RemoveComponent<ignite::CircleCollider2DComponent>(); removed = true; }
        break;
    case ignite::CompType_Rigidbody2D:
        if (entity.HasComponent<ignite::Rigidbody2DComponent>()) { entity.RemoveComponent<ignite::Rigidbody2DComponent>(); removed = true; }
        break;
    case ignite::CompType_Rigidbody:
        if (entity.HasComponent<ignite::RigidbodyComponent>()) { entity.RemoveComponent<ignite::RigidbodyComponent>(); removed = true; }
        break;
    case ignite::CompType_PlaneCollider:
        if (entity.HasComponent<ignite::PlaneColliderComponent>()) { entity.RemoveComponent<ignite::PlaneColliderComponent>(); removed = true; }
        break;
    case ignite::CompType_BoxCollider:
        if (entity.HasComponent<ignite::BoxColliderComponent>()) { entity.RemoveComponent<ignite::BoxColliderComponent>(); removed = true; }
        break;
    case ignite::CompType_SphereCollider:
        if (entity.HasComponent<ignite::SphereColliderComponent>()) { entity.RemoveComponent<ignite::SphereColliderComponent>(); removed = true; }
        break;
    case ignite::CompType_CapsuleCollider:
        if (entity.HasComponent<ignite::CapsuleColliderComponent>()) { entity.RemoveComponent<ignite::CapsuleColliderComponent>(); removed = true; }
        break;
    case ignite::CompType_MeshCollider:
        if (entity.HasComponent<ignite::MeshColliderComponent>()) { entity.RemoveComponent<ignite::MeshColliderComponent>(); removed = true; }
        break;
    case ignite::CompType_AudioSource:
        if (entity.HasComponent<ignite::AudioSourceComponent>()) { entity.RemoveComponent<ignite::AudioSourceComponent>(); removed = true; }
        break;
    case ignite::CompType_Script:
        if (entity.HasComponent<ignite::ScriptComponent>()) { entity.RemoveComponent<ignite::ScriptComponent>(); removed = true; }
        break;
    case ignite::CompType_WorldEnvironment:
        if (entity.HasComponent<ignite::WorldEnvironment>()) { entity.RemoveComponent<ignite::WorldEnvironment>(); removed = true; }
        break;
    case ignite::CompType_Animator2D:
        if (entity.HasComponent<ignite::Animator2DComponent>()) { entity.RemoveComponent<ignite::Animator2DComponent>(); removed = true; }
        break;
    case ignite::CompType_PointLight:
        if (entity.HasComponent<ignite::PointLightComponent>()) { entity.RemoveComponent<ignite::PointLightComponent>(); removed = true; }
        break;
    case ignite::CompType_SpotLight:
        if (entity.HasComponent<ignite::SpotLightComponent>()) { entity.RemoveComponent<ignite::SpotLightComponent>(); removed = true; }
        break;
    case ignite::CompType_CharacterController:
        if (entity.HasComponent<ignite::CharacterControllerComponent>()) { entity.RemoveComponent<ignite::CharacterControllerComponent>(); removed = true; }
        break;
    case ignite::CompType_Terrain:
        if (entity.HasComponent<ignite::TerrainComponent>()) { entity.RemoveComponent<ignite::TerrainComponent>(); removed = true; }
        break;
    case ignite::CompType_HeightFieldCollider:
        if (entity.HasComponent<ignite::HeightFieldColliderComponent>()) { entity.RemoveComponent<ignite::HeightFieldColliderComponent>(); removed = true; }
        break;
    case ignite::CompType_Prefab:
        if (entity.HasComponent<ignite::PrefabComponent>()) { entity.RemoveComponent<ignite::PrefabComponent>(); removed = true; }
        break;
    case ignite::CompType_ParticleSystem:
        if (entity.HasComponent<ignite::ParticleSystemComponent>()) { entity.RemoveComponent<ignite::ParticleSystemComponent>(); removed = true; }
        break;
    case ignite::CompType_PhysicsJoint:
        if (entity.HasComponent<ignite::PhysicsJointComponent>()) { entity.RemoveComponent<ignite::PhysicsJointComponent>(); removed = true; }
        break;
    case ignite::CompType_NetworkIdentity:
        if (entity.HasComponent<ignite::NetworkIdentityComponent>()) { entity.RemoveComponent<ignite::NetworkIdentityComponent>(); removed = true; }
        break;
    case ignite::CompType_LuaScript:
        if (entity.HasComponent<ignite::LuaScriptComponent>()) { entity.RemoveComponent<ignite::LuaScriptComponent>(); removed = true; }
        break;
    case ignite::CompType_IrradianceVolume:
        if (entity.HasComponent<ignite::IrradianceVolumeComponent>()) { entity.RemoveComponent<ignite::IrradianceVolumeComponent>(); removed = true; }
        break;
    case ignite::CompType_ReflectionProbe:
        if (entity.HasComponent<ignite::ReflectionProbeComponent>()) { entity.RemoveComponent<ignite::ReflectionProbeComponent>(); removed = true; }
        break;
    case ignite::CompType_AudioListener:
        if (entity.HasComponent<ignite::AudioListenerComponent>()) { entity.RemoveComponent<ignite::AudioListenerComponent>(); removed = true; }
        break;
    case ignite::CompType_Vehicle:
        if (entity.HasComponent<ignite::VehicleComponent>()) { entity.RemoveComponent<ignite::VehicleComponent>(); removed = true; }
        break;
    case ignite::CompType_Ragdoll:
        if (entity.HasComponent<ignite::RagdollComponent>()) { entity.RemoveComponent<ignite::RagdollComponent>(); removed = true; }
        break;
    case ignite::CompType_NavMesh:
        if (entity.HasComponent<ignite::NavMeshComponent>()) { entity.RemoveComponent<ignite::NavMeshComponent>(); removed = true; }
        break;
    case ignite::CompType_NavAgent:
        if (entity.HasComponent<ignite::NavAgentComponent>()) { entity.RemoveComponent<ignite::NavAgentComponent>(); removed = true; }
        break;
    case ignite::CompType_BehaviorTree:
        if (entity.HasComponent<ignite::BehaviorTreeComponent>()) { entity.RemoveComponent<ignite::BehaviorTreeComponent>(); removed = true; }
        break;
    case ignite::CompType_Decal:
        if (entity.HasComponent<ignite::DecalComponent>()) { entity.RemoveComponent<ignite::DecalComponent>(); removed = true; }
        break;
    case ignite::CompType_VirtualCamera:
        if (entity.HasComponent<ignite::VirtualCameraComponent>()) { entity.RemoveComponent<ignite::VirtualCameraComponent>(); removed = true; }
        break;
    case ignite::CompType_SpringArm:
        if (entity.HasComponent<ignite::SpringArmComponent>()) { entity.RemoveComponent<ignite::SpringArmComponent>(); removed = true; }
        break;
    case ignite::CompType_TimeDilation:
        if (entity.HasComponent<ignite::TimeDilationComponent>()) { entity.RemoveComponent<ignite::TimeDilationComponent>(); removed = true; }
        break;
    case ignite::CompType_GameplayTag:
        if (entity.HasComponent<ignite::GameplayTagComponent>()) { entity.RemoveComponent<ignite::GameplayTagComponent>(); removed = true; }
        break;
    case ignite::CompType_VfxEffect:
        if (entity.HasComponent<ignite::VfxEffectComponent>()) { entity.RemoveComponent<ignite::VfxEffectComponent>(); removed = true; }
        break;
    case ignite::CompType_TrailRenderer:
        if (entity.HasComponent<ignite::TrailRendererComponent>()) { entity.RemoveComponent<ignite::TrailRendererComponent>(); removed = true; }
        break;
    case ignite::CompType_AudioReverbZone:
        if (entity.HasComponent<ignite::AudioReverbZoneComponent>()) { entity.RemoveComponent<ignite::AudioReverbZoneComponent>(); removed = true; }
        break;
    case ignite::CompType_SaveableEntity:
        if (entity.HasComponent<ignite::SaveableEntityComponent>()) { entity.RemoveComponent<ignite::SaveableEntityComponent>(); removed = true; }
        break;
    case ignite::CompType_StreamingVolume:
        if (entity.HasComponent<ignite::StreamingVolumeComponent>()) { entity.RemoveComponent<ignite::StreamingVolumeComponent>(); removed = true; }
        break;
    default:
        return false;
    }

    if (!removed)
        return false;

    scene->SetDirtyFlag(true);
    ignite::EditorHostLayer::BumpSceneRevision();
    return true;
}

IGN_API void Ignite_Scene_Play()
{
    s_HasLastGameMouse = false;
    if (s_EmbeddedApp)
         s_EmbeddedApp->ScenePlay();
}

IGN_API void Ignite_Scene_Stop()
{
    s_HasLastGameMouse = false;
    if (s_EmbeddedApp)
        s_EmbeddedApp->SceneStop();
}

IGN_API void Ignite_Scene_Simulate()
{
    if (s_EmbeddedApp)
        s_EmbeddedApp->SceneSimulate();
}

IGN_API void Ignite_Scene_Pause()
{
    if (s_EmbeddedApp)
        s_EmbeddedApp->ScenePause();
}

IGN_API void Ignite_Scene_StepFrame(int frames)
{
    if (s_EmbeddedApp)
        s_EmbeddedApp->SceneStepFrame(frames);
}

IGN_API int Ignite_Scene_GetState()
{
    if (s_EmbeddedApp)
        return s_EmbeddedApp->SceneGetState();
    return 1;
}

IGN_API void Ignite_Scene_SetPieEjected(bool ejected)
{
    if (s_EmbeddedApp)
        s_EmbeddedApp->SetPieEjected(ejected);
}

IGN_API bool Ignite_Scene_IsPieEjected()
{
    return s_EmbeddedApp ? s_EmbeddedApp->IsPieEjected() : false;
}

IGN_API void Ignite_Scene_SetGameplayPaused(bool paused)
{
    if (Ref<ignite::Scene> scene = helper::GetActiveScene())
        scene->SetGameplayPaused(paused);
}

IGN_API bool Ignite_Scene_IsGameplayPaused()
{
    Ref<ignite::Scene> scene = helper::GetActiveScene();
    return scene && scene->IsGameplayPaused();
}

IGN_API bool Ignite_Entity_SetCamera(uint64_t uuid, bool isPerspective, float fov, float nearPlane, float farPlane, float orthoSize)
{
    if (!ignite::validation::IsFiniteInRange(fov, 1.0f, 179.0f) ||
        !ignite::validation::IsFiniteInRange(nearPlane, 0.0001f, 10000.0f) ||
        !ignite::validation::IsFiniteFloat(farPlane) ||
        farPlane <= nearPlane ||
        !ignite::validation::IsFiniteInRange(orthoSize, 0.01f, 100000.0f))
    {
        SetLastError("Invalid camera parameter values.");
        return false;
    }
    auto scene = helper::GetActiveScene();
    if (!scene) return false;
    auto entity = ignite::SceneManager::GetEntity(scene.get(), ignite::UUID(uuid));
    if (!entity || !entity.HasComponent<ignite::CameraComponent>()) return false;
    auto &comp = entity.GetComponent<ignite::CameraComponent>();
    comp.camera.projectionType = isPerspective ? ignite::ProjectionType::Perspective : ignite::ProjectionType::Orthographic;
    comp.camera.fov = fov;
    comp.camera.nearPlane = nearPlane;
    comp.camera.farPlane = farPlane;
    comp.camera.orthoSize = orthoSize;
    scene->SetDirtyFlag(true);
    return true;
}

IGN_API bool Ignite_Entity_SetDirectionalLight(uint64_t uuid, float r, float g, float b, float a, float intensity, float shadowDistance, bool castShadows)
{
    if (!ignite::validation::IsFiniteFloat(r) || !ignite::validation::IsFiniteFloat(g) ||
        !ignite::validation::IsFiniteFloat(b) || !ignite::validation::IsFiniteFloat(a) ||
        !ignite::validation::IsFiniteInRange(intensity, 0.0f, 1000.0f) ||
        !ignite::validation::IsFiniteInRange(shadowDistance, 0.1f, 10000.0f))
    {
        SetLastError("Invalid directional light values.");
        return false;
    }
    auto scene = helper::GetActiveScene();
    if (!scene) return false;
    auto entity = ignite::SceneManager::GetEntity(scene.get(), ignite::UUID(uuid));
    if (!entity || !entity.HasComponent<ignite::DirectionalLightComponent>()) return false;
    auto &comp = entity.GetComponent<ignite::DirectionalLightComponent>();
    comp.color = glm::vec4(r, g, b, a);
    comp.intensity = intensity;
    comp.shadowDistance = shadowDistance;
    comp.cascadeShadow = castShadows;
    scene->SetDirtyFlag(true);
    return true;
}

IGN_API bool Ignite_Entity_SetPointLight(uint64_t uuid, float r, float g, float b, float a, float intensity, float range, bool enabled)
{
    if (!ignite::validation::IsFiniteFloat(r) || !ignite::validation::IsFiniteFloat(g) ||
        !ignite::validation::IsFiniteFloat(b) || !ignite::validation::IsFiniteFloat(a) ||
        !ignite::validation::IsFiniteInRange(intensity, 0.0f, 10000.0f) ||
        !ignite::validation::IsFiniteInRange(range, 0.01f, 10000.0f))
    {
        SetLastError("Invalid point light values.");
        return false;
    }
    auto scene = helper::GetActiveScene();
    if (!scene) return false;
    auto entity = ignite::SceneManager::GetEntity(scene.get(), ignite::UUID(uuid));
    if (!entity || !entity.HasComponent<ignite::PointLightComponent>()) return false;
    auto &comp = entity.GetComponent<ignite::PointLightComponent>();
    comp.color = glm::vec4(r, g, b, a);
    comp.intensity = intensity;
    comp.range = range;
    comp.enabled = enabled;
    scene->SetDirtyFlag(true);
    return true;
}

IGN_API bool Ignite_Entity_SetSpotLight(uint64_t uuid, float r, float g, float b, float a, float intensity, float range, float innerCone, float outerCone, bool enabled)
{
    if (!ignite::validation::IsFiniteFloat(r) || !ignite::validation::IsFiniteFloat(g) ||
        !ignite::validation::IsFiniteFloat(b) || !ignite::validation::IsFiniteFloat(a) ||
        !ignite::validation::IsFiniteInRange(intensity, 0.0f, 10000.0f) ||
        !ignite::validation::IsFiniteInRange(range, 0.01f, 10000.0f) ||
        !ignite::validation::IsFiniteInRange(innerCone, 0.0f, 179.0f) ||
        !ignite::validation::IsFiniteInRange(outerCone, 0.0f, 179.0f))
    {
        SetLastError("Invalid spot light values.");
        return false;
    }
    auto scene = helper::GetActiveScene();
    if (!scene) return false;
    auto entity = ignite::SceneManager::GetEntity(scene.get(), ignite::UUID(uuid));
    if (!entity || !entity.HasComponent<ignite::SpotLightComponent>()) return false;
    auto &comp = entity.GetComponent<ignite::SpotLightComponent>();
    comp.color = glm::vec4(r, g, b, a);
    comp.intensity = intensity;
    comp.range = range;
    comp.innerConeAngle = innerCone;
    comp.outerConeAngle = std::max(outerCone, innerCone);
    comp.enabled = enabled;
    scene->SetDirtyFlag(true);
    return true;
}

IGN_API bool Ignite_Entity_SetPointLight2D(uint64_t uuid, float r, float g, float b, float a, float radius, float intensity, bool enabled)
{
    auto scene = helper::GetActiveScene();
    if (!scene) return false;
    auto entity = ignite::SceneManager::GetEntity(scene.get(), ignite::UUID(uuid));
    if (!entity || !entity.HasComponent<ignite::PointLight2DComponent>()) return false;
    auto &comp = entity.GetComponent<ignite::PointLight2DComponent>();
    comp.color = glm::vec4(r, g, b, a);
    comp.radius = radius;
    comp.intensity = intensity;
    comp.enabled = enabled;
    scene->SetDirtyFlag(true);
    return true;
}

IGN_API bool Ignite_Entity_SetSprite2D(uint64_t uuid, float r, float g, float b, float a, float tilingX, float tilingY, bool flipX, bool flipY)
{
    auto scene = helper::GetActiveScene();
    if (!scene) return false;
    auto entity = ignite::SceneManager::GetEntity(scene.get(), ignite::UUID(uuid));
    if (!entity || !entity.HasComponent<ignite::Sprite2DComponent>()) return false;
    auto &comp = entity.GetComponent<ignite::Sprite2DComponent>();
    comp.color = glm::vec4(r, g, b, a);
    comp.tilingFactor = glm::vec2(tilingX, tilingY);
    comp.flipX = flipX;
    comp.flipY = flipY;
    scene->SetDirtyFlag(true);
    return true;
}

IGN_API bool Ignite_Entity_SetCircle2D(uint64_t uuid, float r, float g, float b, float a, float thickness, float fade)
{
    auto scene = helper::GetActiveScene();
    if (!scene) return false;
    auto entity = ignite::SceneManager::GetEntity(scene.get(), ignite::UUID(uuid));
    if (!entity || !entity.HasComponent<ignite::Circle2DComponent>()) return false;
    auto &comp = entity.GetComponent<ignite::Circle2DComponent>();
    comp.color = glm::vec4(r, g, b, a);
    comp.thickness = thickness;
    comp.fade = fade;
    scene->SetDirtyFlag(true);
    return true;
}

IGN_API bool Ignite_Entity_SetRigidbody(uint64_t uuid, int bodyType, float mass, float linearDamping, float angularDamping, float friction, float restitution, bool useGravity)
{
    if (!IsPhysicsBodyTypeValid(bodyType) ||
        !ignite::validation::IsFiniteInRange(mass, 0.0f, 1e6f) ||
        !ignite::validation::IsFiniteInRange(linearDamping, 0.0f, 100.0f) ||
        !ignite::validation::IsFiniteInRange(angularDamping, 0.0f, 100.0f) ||
        !ignite::validation::IsFiniteInRange(friction, 0.0f, 10.0f) ||
        !ignite::validation::IsFiniteInRange(restitution, 0.0f, 2.0f))
    {
        SetLastError("Invalid rigidbody parameter values.");
        return false;
    }
    auto scene = helper::GetActiveScene();
    if (!scene) return false;
    auto entity = ignite::SceneManager::GetEntity(scene.get(), ignite::UUID(uuid));
    if (!entity || !entity.HasComponent<ignite::RigidbodyComponent>()) return false;
    auto &comp = entity.GetComponent<ignite::RigidbodyComponent>();
    comp.bodyType = static_cast<ignite::physics::BodyType>(bodyType);
    comp.mass = mass;
    comp.linearDamping = linearDamping;
    comp.angularDamping = angularDamping;
    comp.friction = friction;
    comp.restitution = restitution;
    comp.useGravity = useGravity;
    scene->SetDirtyFlag(true);
    return true;
}

IGN_API bool Ignite_Entity_SetRigidbody2D(uint64_t uuid, int bodyType, float gravityScale, float linearDamping, float angularDamping, bool fixedRotation, bool isAwake, bool isEnabled)
{
    if (!IsPhysicsBodyTypeValid(bodyType) ||
        !ignite::validation::IsFiniteFloat(gravityScale) ||
        !ignite::validation::IsFiniteInRange(linearDamping, 0.0f, 100.0f) ||
        !ignite::validation::IsFiniteInRange(angularDamping, 0.0f, 100.0f))
    {
        SetLastError("Invalid 2D rigidbody parameter values.");
        return false;
    }
    auto scene = helper::GetActiveScene();
    if (!scene) return false;
    auto entity = ignite::SceneManager::GetEntity(scene.get(), ignite::UUID(uuid));
    if (!entity || !entity.HasComponent<ignite::Rigidbody2DComponent>()) return false;
    auto &comp = entity.GetComponent<ignite::Rigidbody2DComponent>();
    comp.bodyType = static_cast<ignite::physics::BodyType>(bodyType);
    comp.gravityScale = gravityScale;
    comp.linearDamping = linearDamping;
    comp.angularDamping = angularDamping;
    comp.fixedRotation = fixedRotation;
    comp.isAwake = isAwake;
    comp.isEnabled = isEnabled;
    scene->SetDirtyFlag(true);
    return true;
}

IGN_API bool Ignite_Entity_SetBoxCollider(uint64_t uuid, float cx, float cy, float cz, float sx, float sy, float sz)
{
    auto scene = helper::GetActiveScene();
    if (!scene) return false;
    auto entity = ignite::SceneManager::GetEntity(scene.get(), ignite::UUID(uuid));
    if (!entity || !entity.HasComponent<ignite::BoxColliderComponent>()) return false;
    auto &comp = entity.GetComponent<ignite::BoxColliderComponent>();
    comp.center = glm::vec3(cx, cy, cz);
    comp.scale = glm::vec3(sx, sy, sz);
    scene->SetDirtyFlag(true);
    return true;
}

IGN_API bool Ignite_Entity_SetSphereCollider(uint64_t uuid, float cx, float cy, float cz, float radius)
{
    auto scene = helper::GetActiveScene();
    if (!scene) return false;
    auto entity = ignite::SceneManager::GetEntity(scene.get(), ignite::UUID(uuid));
    if (!entity || !entity.HasComponent<ignite::SphereColliderComponent>()) return false;
    auto &comp = entity.GetComponent<ignite::SphereColliderComponent>();
    comp.center = glm::vec3(cx, cy, cz);
    comp.radius = radius;
    scene->SetDirtyFlag(true);
    return true;
}

IGN_API bool Ignite_Entity_SetCapsuleCollider(uint64_t uuid, float cx, float cy, float cz, float radius, float height)
{
    auto scene = helper::GetActiveScene();
    if (!scene) return false;
    auto entity = ignite::SceneManager::GetEntity(scene.get(), ignite::UUID(uuid));
    if (!entity || !entity.HasComponent<ignite::CapsuleColliderComponent>()) return false;
    auto &comp = entity.GetComponent<ignite::CapsuleColliderComponent>();
    comp.center = glm::vec3(cx, cy, cz);
    comp.radius = radius;
    comp.height = height;
    scene->SetDirtyFlag(true);
    return true;
}

IGN_API bool Ignite_Entity_SetBoxCollider2D(uint64_t uuid, float ox, float oy, float sx, float sy, float density, float friction, float restitution, bool isSensor)
{
    auto scene = helper::GetActiveScene();
    if (!scene) return false;
    auto entity = ignite::SceneManager::GetEntity(scene.get(), ignite::UUID(uuid));
    if (!entity || !entity.HasComponent<ignite::BoxCollider2DComponent>()) return false;
    auto &comp = entity.GetComponent<ignite::BoxCollider2DComponent>();
    comp.offset = glm::vec2(ox, oy);
    comp.size = glm::vec2(sx, sy);
    comp.density = density;
    comp.friction = friction;
    comp.restitution = restitution;
    comp.isSensor = isSensor;
    scene->SetDirtyFlag(true);
    return true;
}

IGN_API bool Ignite_Entity_SetCircleCollider2D(uint64_t uuid, float cx, float cy, float radius, float density, float friction, float restitution, bool isSensor)
{
    auto scene = helper::GetActiveScene();
    if (!scene) return false;
    auto entity = ignite::SceneManager::GetEntity(scene.get(), ignite::UUID(uuid));
    if (!entity || !entity.HasComponent<ignite::CircleCollider2DComponent>()) return false;
    auto &comp = entity.GetComponent<ignite::CircleCollider2DComponent>();
    comp.center = glm::vec2(cx, cy);
    comp.radius = radius;
    comp.density = density;
    comp.friction = friction;
    comp.restitution = restitution;
    comp.isSensor = isSensor;
    scene->SetDirtyFlag(true);
    return true;
}

IGN_API bool Ignite_Entity_SetCharacterController(uint64_t uuid, float radius, float height, float stepHeight, float slopeAngle, float mass, float friction)
{
    auto scene = helper::GetActiveScene();
    if (!scene) return false;
    auto entity = ignite::SceneManager::GetEntity(scene.get(), ignite::UUID(uuid));
    if (!entity || !entity.HasComponent<ignite::CharacterControllerComponent>()) return false;
    auto &comp = entity.GetComponent<ignite::CharacterControllerComponent>();
    comp.radius = radius;
    comp.height = height;
    comp.maxStepHeight = stepHeight;
    comp.maxSlopeAngle = slopeAngle;
    comp.mass = mass;
    comp.friction = friction;
    scene->SetDirtyFlag(true);
    return true;
}

IGN_API bool Ignite_Entity_SetAudioSource(uint64_t uuid, float volume, float pitch, float pan, bool playOnStart, bool loop)
{
    auto scene = helper::GetActiveScene();
    if (!scene) return false;
    auto entity = ignite::SceneManager::GetEntity(scene.get(), ignite::UUID(uuid));
    if (!entity || !entity.HasComponent<ignite::AudioSourceComponent>()) return false;
    auto &comp = entity.GetComponent<ignite::AudioSourceComponent>();
    comp.volume = volume;
    comp.pitch = pitch;
    comp.pan = pan;
    comp.playOnStart = playOnStart;
    comp.loop = loop;
    scene->SetDirtyFlag(true);
    return true;
}

IGN_API bool Ignite_Entity_SetText(uint64_t uuid, const char *text, float r, float g, float b, float a, float kerning, float lineSpacing, bool screenSpace)
{
    auto scene = helper::GetActiveScene();
    if (!scene) return false;
    auto entity = ignite::SceneManager::GetEntity(scene.get(), ignite::UUID(uuid));
    if (!entity || !entity.HasComponent<ignite::TextComponent>()) return false;
    auto &comp = entity.GetComponent<ignite::TextComponent>();
    if (text) comp.text = text;
    comp.color = glm::vec4(r, g, b, a);
    comp.kerning = kerning;
    comp.lineSpacing = lineSpacing;
    comp.screenSpace = screenSpace;
    scene->SetDirtyFlag(true);
    return true;
}

IGN_API bool Ignite_Entity_SetWorldEnvironment(uint64_t uuid, float exposure, float gamma, float ambient, float fogDensity, float fr, float fg, float fb, float fa, float fogStart, float fogEnd)
{
    auto scene = helper::GetActiveScene();
    if (!scene) return false;
    auto entity = ignite::SceneManager::GetEntity(scene.get(), ignite::UUID(uuid));
    if (!entity || !entity.HasComponent<ignite::WorldEnvironment>()) return false;
    auto &comp = entity.GetComponent<ignite::WorldEnvironment>();
    comp.exposure = exposure;
    comp.gamma = gamma;
    comp.ambient = ambient;
    comp.fogDensity = fogDensity;
    comp.fogColor = glm::vec4(fr, fg, fb, fa);
    comp.fogStart = fogStart;
    comp.fogEnd = fogEnd;
    comp.dirtyEnvironment = true;
    scene->SetDirtyFlag(true);
    return true;
}

// ======================================
// Window & Event System API
// ======================================
IGN_API void Ignite_Window_RegisterExternalWindowID(uint32_t sdlWindowId)
{
    if (s_EmbeddedApp && s_EmbeddedApp->GetWindow())
    {
        s_EmbeddedApp->GetWindow()->RegisterExternalWindowID(static_cast<SDL_WindowID>(sdlWindowId));
    }
}

IGN_API void Ignite_Window_UnregisterExternalWindowID(uint32_t sdlWindowId)
{
    if (s_EmbeddedApp && s_EmbeddedApp->GetWindow())
    {
        s_EmbeddedApp->GetWindow()->UnregisterExternalWindowID(static_cast<SDL_WindowID>(sdlWindowId));
    }
}

IGN_API void Ignite_Input_InjectKeyEvent(int sdlKeycode, bool isDown, uint16_t mod, bool repeat)
{
    const bool gameplayEnabled = ignite::InputSystem::IsGameplayInputEnabled();
    bool uiTextFocused = false;
    if (gameplayEnabled)
    {
        (void)ignite::GameUISystem::ProcessKeyEvent(sdlKeycode, isDown, mod);
        uiTextFocused = ignite::GameUISystem::IsTextInputFocused();
    }

    if (auto *activeInput = ignite::InputSystem::GetActiveSystem())
    {
        activeInput->SetModifier(ignite::KeyMod::Shift, (mod & SDL_KMOD_SHIFT) != 0);
        activeInput->SetModifier(ignite::KeyMod::Control, (mod & SDL_KMOD_CTRL) != 0);
        activeInput->SetModifier(ignite::KeyMod::LeftAlt, (mod & SDL_KMOD_LALT) != 0);
        activeInput->SetModifier(ignite::KeyMod::RightAlt, (mod & SDL_KMOD_RALT) != 0);
        activeInput->SetModifier(ignite::KeyMod::LeftShift, (mod & SDL_KMOD_LSHIFT) != 0);
        activeInput->SetModifier(ignite::KeyMod::RightShift, (mod & SDL_KMOD_RSHIFT) != 0);
        activeInput->SetModifier(ignite::KeyMod::LeftControl, (mod & SDL_KMOD_LCTRL) != 0);
        activeInput->SetModifier(ignite::KeyMod::RightControl, (mod & SDL_KMOD_RCTRL) != 0);
        // Never latch new gameplay keys while typing into an in-game RmlUi input,
        // but always allow key-up events through so held keys never get stuck.
        if (!isDown || !uiTextFocused || sdlKeycode == SDLK_ESCAPE)
            activeInput->SetKey(static_cast<SDL_Keycode>(sdlKeycode), isDown);
    }

    if (auto *app = ignite::Application::GetInstance())
    {
        if (isDown)
        {
            ignite::KeyPressedEvent e(static_cast<KeyCode>(sdlKeycode), repeat ? 1 : 0);
            e.SetSource(ignite::EventSource::Viewport);
            app->OnEvent(e);
        }
        else
        {
            ignite::KeyReleasedEvent e(static_cast<KeyCode>(sdlKeycode));
            e.SetSource(ignite::EventSource::Viewport);
            app->OnEvent(e);
        }
    }
}

IGN_API void Ignite_Input_InjectMouseButton(int button, bool isDown, float x, float y)
{
    if (isDown)
    {
        s_LastInjectedMouseX = x;
        s_LastInjectedMouseY = y;
        s_HasLastInjectedMouse = true;
    }

    if (auto *activeInput = ignite::InputSystem::GetActiveSystem())
    {
        activeInput->SetMousePosition(static_cast<int>(x), static_cast<int>(y));
        activeInput->SetMouseButton(static_cast<MouseCode>(button), isDown);
    }

    if (ImGui::GetCurrentContext() != nullptr)
    {
        ImGuiIO &io = ImGui::GetIO();
        io.AddMousePosEvent(x, y);
        int imguiBtn = -1;
        if (button == 1) imguiBtn = 0;       // Left
        else if (button == 2) imguiBtn = 2;  // Middle
        else if (button == 3) imguiBtn = 1;  // Right
        if (imguiBtn >= 0)
            io.AddMouseButtonEvent(imguiBtn, isDown);
    }

    if (auto *app = ignite::Application::GetInstance())
    {
        if (isDown)
        {
            ignite::MouseButtonPressedEvent e(static_cast<MouseCode>(button));
            e.SetSource(ignite::EventSource::Viewport);
            app->OnEvent(e);
        }
        else
        {
            ignite::MouseButtonReleasedEvent e(static_cast<MouseCode>(button));
            e.SetSource(ignite::EventSource::Viewport);
            app->OnEvent(e);
        }
    }
}

IGN_API void Ignite_Input_InjectMouseMove(float x, float y)
{
    if (auto *activeInput = ignite::InputSystem::GetActiveSystem())
    {
        activeInput->SetMousePosition(x, y);
        if (s_HasLastInjectedMouse)
        {
            activeInput->AddMouseDelta(x - s_LastInjectedMouseX, y - s_LastInjectedMouseY);
        }
        s_LastInjectedMouseX = x;
        s_LastInjectedMouseY = y;
        s_HasLastInjectedMouse = true;
    }

    if (ImGui::GetCurrentContext() != nullptr)
    {
        ImGui::GetIO().AddMousePosEvent(x, y);
    }

    if (auto *app = ignite::Application::GetInstance())
    {
        ignite::MouseMovedEvent e(static_cast<int>(x), static_cast<int>(y));
        e.SetSource(ignite::EventSource::Viewport);
        app->OnEvent(e);
    }
}

IGN_API void Ignite_Input_InjectMouseDelta(float dx, float dy)
{
    if (!ignite::validation::IsFiniteFloat(dx) || !ignite::validation::IsFiniteFloat(dy))
        return;

    if (auto *activeInput = ignite::InputSystem::GetActiveSystem())
    {
        activeInput->AddMouseDelta(dx, dy);
    }
}

IGN_API void Ignite_Input_SetRelativeDragActive(bool active)
{
    if (auto *activeInput = ignite::InputSystem::GetActiveSystem())
    {
        activeInput->SetRelativeDragActive(active);
    }
}

IGN_API void Ignite_Input_InjectMouseScroll(float xOffset, float yOffset)
{
    if (ImGui::GetCurrentContext() != nullptr)
    {
        ImGui::GetIO().AddMouseWheelEvent(xOffset, yOffset);
    }

    if (auto *app = ignite::Application::GetInstance())
    {
        ignite::MouseScrolledEvent e(xOffset, yOffset);
        e.SetSource(ignite::EventSource::Viewport);
        app->OnEvent(e);
    }
}

IGN_API void Ignite_Input_ResetMouseTracking()
{
    s_HasLastInjectedMouse = false;
    s_HasLastGameMouse = false;
    if (auto *activeInput = ignite::InputSystem::GetActiveSystem())
    {
        activeInput->ResetMouseDelta();
    }
    if (s_EmbeddedApp && s_EmbeddedApp->GetEditorHostLayer())
    {
        s_EmbeddedApp->GetEditorHostLayer()->GetEditorCamera().ResetMouseTracking();
    }
}

IGN_API void Ignite_Input_SetGameplayInputEnabled(bool enabled)
{
    ignite::InputSystem::SetGameplayInputEnabled(enabled);
}

IGN_API bool Ignite_Input_IsGameplayInputEnabled()
{
    return ignite::InputSystem::IsGameplayInputEnabled();
}

IGN_API void Ignite_UI_TriggerHotReload()
{
    ignite::GameUISystem::TriggerHotReload();
}

// ======================================
// Editor Undo/Redo & Window Settings API
// ======================================
IGN_API bool Ignite_Editor_Undo()
{
    if (auto *cmd = ignite::Application::GetCommandManager())
    {
        const bool ok = cmd->Undo();
        if (ok)
            ignite::EditorHostLayer::BumpSceneRevision();
        return ok;
    }
    return false;
}

IGN_API bool Ignite_Editor_Redo()
{
    if (auto *cmd = ignite::Application::GetCommandManager())
    {
        const bool ok = cmd->Redo();
        if (ok)
            ignite::EditorHostLayer::BumpSceneRevision();
        return ok;
    }
    return false;
}

IGN_API bool Ignite_Editor_CanUndo()
{
    if (auto *cmd = ignite::Application::GetCommandManager())
    {
        return cmd->CanUndo();
    }
    return false;
}

IGN_API bool Ignite_Editor_CanRedo()
{
    if (auto *cmd = ignite::Application::GetCommandManager())
    {
        return cmd->CanRedo();
    }
    return false;
}

IGN_API const char *Ignite_Editor_GetUndoName()
{
    s_UndoNameBuffer.clear();
    if (auto *cmd = ignite::Application::GetCommandManager())
    {
        s_UndoNameBuffer = cmd->GetSceneHistory().GetUndoName();
    }
    return s_UndoNameBuffer.c_str();
}

IGN_API const char *Ignite_Editor_GetRedoName()
{
    s_RedoNameBuffer.clear();
    if (auto *cmd = ignite::Application::GetCommandManager())
    {
        s_RedoNameBuffer = cmd->GetSceneHistory().GetRedoName();
    }
    return s_RedoNameBuffer.c_str();
}

IGN_API bool Ignite_Window_IsVsyncEnabled()
{
    if (auto *dm = ignite::DeviceManager::GetInstance())
    {
        return dm->IsVsyncEnabled();
    }
    return false;
}

IGN_API void Ignite_Window_SetVsyncEnabled(bool enabled)
{
    if (auto *dm = ignite::DeviceManager::GetInstance())
    {
        if (enabled)
            dm->EnableVsync();
        else
            dm->DisableVsync();
    }
}

extern "C++" {
namespace
{
    using Json = nlohmann::json;

    static Json Vec2Json(const glm::vec2 &v) { return Json::array({ v.x, v.y }); }
    static Json Vec3Json(const glm::vec3 &v) { return Json::array({ v.x, v.y, v.z }); }
    static Json Vec4Json(const glm::vec4 &v) { return Json::array({ v.x, v.y, v.z, v.w }); }

    static void ReadVec2(const Json &j, const char *key, glm::vec2 &out)
    {
        if (j.contains(key) && j[key].is_array() && j[key].size() >= 2)
        {
            out.x = j[key][0].get<float>();
            out.y = j[key][1].get<float>();
        }
    }

    static void ReadVec3(const Json &j, const char *key, glm::vec3 &out)
    {
        if (j.contains(key) && j[key].is_array() && j[key].size() >= 3)
        {
            out.x = j[key][0].get<float>();
            out.y = j[key][1].get<float>();
            out.z = j[key][2].get<float>();
        }
    }

    static void ReadVec4(const Json &j, const char *key, glm::vec4 &out)
    {
        if (j.contains(key) && j[key].is_array() && j[key].size() >= 4)
        {
            out.x = j[key][0].get<float>();
            out.y = j[key][1].get<float>();
            out.z = j[key][2].get<float>();
            out.w = j[key][3].get<float>();
        }
    }

    static ignite::AssetHandle ResolveAssetHandleByPath(ignite::Project *project, ignite::AssetManager *am, const char *pathStr)
    {
        if (!project || !am || !pathStr || !*pathStr)
            return ignite::AssetHandle(0);
        std::filesystem::path raw(pathStr);
        std::filesystem::path rel = raw.is_absolute() ? project->GetProjectRelativeFilepath(raw) : raw.lexically_normal();
        ignite::AssetHandle h = am->GetAssetHandle(rel);
        if (h != ignite::AssetHandle(0))
            return h;
        const std::string targetNorm = rel.generic_string();
        for (const auto &[handle, meta] : am->GetAssetAssetRegistry())
        {
            if (meta.filepath.generic_string() == targetNorm)
                return handle;
        }
        return ignite::AssetHandle(0);
    }
}
}

// ======================================
// M3 Hierarchy, Prefab, Camera & Game Viewport
// ======================================

IGN_API uint64_t Ignite_Scene_CreateFolder(uint64_t parentUuid, const char *name)
{
    Ref<ignite::Scene> scene = helper::GetActiveScene();
    if (!scene)
        return 0;

    ignite::Entity folder = ignite::SceneManager::CreateFolder(scene.get(), (name && *name) ? name : "Folder");
    if (!folder.IsValid())
        return 0;

    if (parentUuid != 0)
    {
        ignite::SceneManager::MoveEntity(scene.get(), folder.GetUUID(), ignite::UUID(parentUuid), (std::numeric_limits<size_t>::max)());
    }
    if (!scene->IsRunning())
    {
        if (auto *cmd = ignite::Application::GetCommandManager())
            cmd->AddCommand(CreateScope<ignite::EntityCreateCommand>(scene.get(), folder, "Create Folder"));
    }
    scene->SetDirtyFlag(true);
    ignite::EditorHostLayer::BumpSceneRevision();
    return static_cast<uint64_t>(folder.GetUUID());
}

IGN_API uint64_t Ignite_Scene_CreateEntityPreset(const char *presetType, uint64_t parentUuid)
{
    Ref<ignite::Scene> scene = helper::GetActiveScene();
    if (!scene || !presetType)
        return 0;

    const std::string preset(presetType);
    ignite::Entity entity{};

    auto prim = [&](ignite::EMeshType mt) {
        return ignite::SceneManager::CreatePrimitive(scene.get(), mt, "");
    };

    if (preset == "Empty") entity = ignite::SceneManager::CreateEmptyEntity(scene.get(), "Empty Entity");
    else if (preset == "Folder") entity = ignite::SceneManager::CreateFolder(scene.get(), "Folder");
    else if (preset == "Cube") entity = prim(ignite::EMeshType::CUBE);
    else if (preset == "Sphere") entity = prim(ignite::EMeshType::SPHERE);
    else if (preset == "UVSphere") entity = prim(ignite::EMeshType::UV_SPHERE);
    else if (preset == "Icosphere") entity = prim(ignite::EMeshType::ICOSPHERE);
    else if (preset == "Plane") entity = prim(ignite::EMeshType::PLANE);
    else if (preset == "Cylinder") entity = prim(ignite::EMeshType::CYLINDER);
    else if (preset == "Capsule") entity = prim(ignite::EMeshType::CAPSULE);
    else if (preset == "Cone") entity = prim(ignite::EMeshType::CONE);
    else if (preset == "Torus") entity = prim(ignite::EMeshType::TORUS);
    else if (preset == "Sprite2D") entity = ignite::SceneManager::CreateSprite(scene.get(), "Sprite");
    else if (preset == "Circle2D") entity = ignite::SceneManager::CreateCircle(scene.get(), "Circle");
    else if (preset == "PointLight2D") entity = ignite::SceneManager::CreatePointLight2D(scene.get(), "Point Light 2D");
    else if (preset == "Camera") entity = ignite::SceneManager::CreateCamera(scene.get(), "Camera");
    else if (preset == "WorldEnvironment") entity = ignite::SceneManager::CreateWorldEnvironment(scene.get(), "World Environment");
    else
    {
        entity = ignite::SceneManager::CreateEmptyEntity(scene.get(), preset);
        if (entity.IsValid())
        {
            if (preset == "DirectionalLight") entity.AddOrReplaceComponent<ignite::DirectionalLightComponent>();
            else if (preset == "PointLight") entity.AddOrReplaceComponent<ignite::PointLightComponent>();
            else if (preset == "SpotLight") entity.AddOrReplaceComponent<ignite::SpotLightComponent>();
            else if (preset == "AudioSource") entity.AddOrReplaceComponent<ignite::AudioSourceComponent>();
            else if (preset == "AudioListener") entity.AddOrReplaceComponent<ignite::AudioListenerComponent>();
            else if (preset == "Text") entity.AddOrReplaceComponent<ignite::TextComponent>();
            else if (preset == "ParticleSystem") entity.AddOrReplaceComponent<ignite::ParticleSystemComponent>();
            else if (preset == "Terrain") entity.AddOrReplaceComponent<ignite::TerrainComponent>();
            else if (preset == "IrradianceVolume") entity.AddOrReplaceComponent<ignite::IrradianceVolumeComponent>();
            else if (preset == "ReflectionProbe") entity.AddOrReplaceComponent<ignite::ReflectionProbeComponent>();
            else if (preset == "Decal") entity.AddOrReplaceComponent<ignite::DecalComponent>();
            else if (preset == "NavMesh") entity.AddOrReplaceComponent<ignite::NavMeshComponent>();
            else if (preset == "Widget") entity.AddOrReplaceComponent<ignite::WidgetComponent>();
        }
    }

    if (!entity.IsValid())
        return 0;

    if (parentUuid != 0)
    {
        ignite::SceneManager::MoveEntity(scene.get(), entity.GetUUID(), ignite::UUID(parentUuid), (std::numeric_limits<size_t>::max)());
    }
    if (!scene->IsRunning())
    {
        if (auto *cmd = ignite::Application::GetCommandManager())
            cmd->AddCommand(CreateScope<ignite::EntityCreateCommand>(scene.get(), entity, "Create " + preset));
    }
    scene->SetDirtyFlag(true);
    ignite::EditorHostLayer::BumpSceneRevision();
    return static_cast<uint64_t>(entity.GetUUID());
}

IGN_API bool Ignite_Scene_ReorderRelativeTo(uint64_t entityUuid, uint64_t targetUuid, int dropPos)
{
    Ref<ignite::Scene> scene = helper::GetActiveScene();
    if (!scene || entityUuid == 0 || targetUuid == 0 || entityUuid == targetUuid)
        return false;

    const ignite::UUID srcId(entityUuid);
    const ignite::UUID dstId(targetUuid);
    ignite::Entity src = ignite::SceneManager::GetEntity(scene.get(), srcId);
    if (!src.IsValid())
        return false;

    const ignite::UUID oldParent = src.GetComponent<ignite::IDComponent>().parent;
    const size_t oldIdx = ignite::SceneManager::GetSiblingIndex(scene.get(), srcId);
    const auto pos = static_cast<ignite::HierarchyDropPosition>(std::clamp(dropPos, 0, 2));

    if (!ignite::SceneManager::ReorderRelativeTo(scene.get(), srcId, dstId, pos))
        return false;

    const ignite::UUID newParent = src.GetComponent<ignite::IDComponent>().parent;
    const size_t newIdx = ignite::SceneManager::GetSiblingIndex(scene.get(), srcId);
    if (!scene->IsRunning() && (oldParent != newParent || oldIdx != newIdx))
    {
        if (auto *cmd = ignite::Application::GetCommandManager())
        {
            std::vector<ignite::HierarchyMoveEntry> entries = { { srcId, oldParent, oldIdx, newParent, newIdx } };
            cmd->AddCommand(CreateScope<ignite::EntityHierarchyMoveCommand>(scene.get(), std::move(entries), "Reorder Entity"));
        }
    }
    scene->SetDirtyFlag(true);
    ignite::EditorHostLayer::BumpSceneRevision();
    return true;
}

IGN_API bool Ignite_Scene_ReorderBatchRelativeTo(const uint64_t *uuids, uint32_t count, uint64_t targetUuid, int dropPos)
{
    Ref<ignite::Scene> scene = helper::GetActiveScene();
    if (!scene || !uuids || count == 0 || targetUuid == 0)
        return false;

    const ignite::UUID dstId(targetUuid);
    ignite::Entity dst = ignite::SceneManager::GetEntity(scene.get(), dstId);
    if (!dst.IsValid())
        return false;

    std::unordered_set<uint64_t> selectedSet;
    selectedSet.reserve(count);
    for (uint32_t i = 0; i < count; ++i)
    {
        if (uuids[i] != 0)
            selectedSet.insert(uuids[i]);
    }

    // Filter out descendants whose ancestor is also selected so hierarchical order stays clean.
    std::vector<ignite::UUID> topLevel;
    topLevel.reserve(count);
    for (uint32_t i = 0; i < count; ++i)
    {
        const uint64_t raw = uuids[i];
        if (raw == 0 || raw == targetUuid)
            continue;
        ignite::Entity e = ignite::SceneManager::GetEntity(scene.get(), ignite::UUID(raw));
        if (!e.IsValid())
            continue;
        bool hasSelectedAncestor = false;
        ignite::UUID curParent = e.GetComponent<ignite::IDComponent>().parent;
        while (curParent != ignite::UUID(0))
        {
            if (selectedSet.contains(static_cast<uint64_t>(curParent)))
            {
                hasSelectedAncestor = true;
                break;
            }
            ignite::Entity pe = ignite::SceneManager::GetEntity(scene.get(), curParent);
            if (!pe.IsValid())
                break;
            curParent = pe.GetComponent<ignite::IDComponent>().parent;
        }
        if (!hasSelectedAncestor)
            topLevel.emplace_back(raw);
    }

    if (topLevel.empty())
        return false;

    const auto basePos = static_cast<ignite::HierarchyDropPosition>(std::clamp(dropPos, 0, 2));
    ignite::UUID prevAnchor = dstId;
    std::vector<ignite::HierarchyMoveEntry> moveEntries;

    for (size_t idx = 0; idx < topLevel.size(); ++idx)
    {
        const ignite::UUID srcId = topLevel[idx];
        if (srcId == dstId || ignite::SceneManager::IsParent(scene.get(), dstId, srcId))
            continue;

        ignite::Entity src = ignite::SceneManager::GetEntity(scene.get(), srcId);
        if (!src.IsValid())
            continue;

        const ignite::UUID oldParent = src.GetComponent<ignite::IDComponent>().parent;
        const size_t oldIdx = ignite::SceneManager::GetSiblingIndex(scene.get(), srcId);

        bool moved = false;
        if ((basePos == ignite::HierarchyDropPosition::Below || basePos == ignite::HierarchyDropPosition::Above) && idx > 0)
        {
            moved = ignite::SceneManager::ReorderRelativeTo(scene.get(), srcId, prevAnchor, ignite::HierarchyDropPosition::Below);
        }
        else
        {
            moved = ignite::SceneManager::ReorderRelativeTo(scene.get(), srcId, dstId, basePos);
        }

        if (moved)
        {
            const ignite::UUID newParent = src.GetComponent<ignite::IDComponent>().parent;
            const size_t newIdx = ignite::SceneManager::GetSiblingIndex(scene.get(), srcId);
            if (oldParent != newParent || oldIdx != newIdx)
                moveEntries.push_back({ srcId, oldParent, oldIdx, newParent, newIdx });
            prevAnchor = srcId;
        }
    }

    if (moveEntries.empty())
        return false;

    if (!scene->IsRunning())
    {
        if (auto *cmd = ignite::Application::GetCommandManager())
        {
            const std::string label = (moveEntries.size() > 1) ? "Reorder Entities" : "Reorder Entity";
            cmd->AddCommand(CreateScope<ignite::EntityHierarchyMoveCommand>(scene.get(), std::move(moveEntries), label));
        }
    }
    scene->SetDirtyFlag(true);
    ignite::EditorHostLayer::BumpSceneRevision();
    return true;
}

IGN_API bool Ignite_Scene_MoveToRoot(const uint64_t *uuids, uint32_t count)
{
    Ref<ignite::Scene> scene = helper::GetActiveScene();
    if (!scene || !uuids || count == 0)
        return false;

    std::unordered_set<uint64_t> selectedSet;
    selectedSet.reserve(count);
    for (uint32_t i = 0; i < count; ++i)
    {
        if (uuids[i] != 0)
            selectedSet.insert(uuids[i]);
    }

    std::vector<ignite::HierarchyMoveEntry> moveEntries;
    for (uint32_t i = 0; i < count; ++i)
    {
        const ignite::UUID srcId(uuids[i]);
        ignite::Entity src = ignite::SceneManager::GetEntity(scene.get(), srcId);
        if (!src.IsValid())
            continue;

        bool hasSelectedAncestor = false;
        ignite::UUID curParent = src.GetComponent<ignite::IDComponent>().parent;
        while (curParent != ignite::UUID(0))
        {
            if (selectedSet.contains(static_cast<uint64_t>(curParent)))
            {
                hasSelectedAncestor = true;
                break;
            }
            ignite::Entity pe = ignite::SceneManager::GetEntity(scene.get(), curParent);
            if (!pe.IsValid())
                break;
            curParent = pe.GetComponent<ignite::IDComponent>().parent;
        }
        if (hasSelectedAncestor)
            continue;

        const ignite::UUID oldParent = src.GetComponent<ignite::IDComponent>().parent;
        const size_t oldIdx = ignite::SceneManager::GetSiblingIndex(scene.get(), srcId);
        if (ignite::SceneManager::MoveEntity(scene.get(), srcId, ignite::UUID(0), (std::numeric_limits<size_t>::max)()))
        {
            const size_t newIdx = ignite::SceneManager::GetSiblingIndex(scene.get(), srcId);
            if (oldParent != ignite::UUID(0) || oldIdx != newIdx)
                moveEntries.push_back({ srcId, oldParent, oldIdx, ignite::UUID(0), newIdx });
        }
    }

    if (moveEntries.empty())
        return false;

    if (!scene->IsRunning())
    {
        if (auto *cmd = ignite::Application::GetCommandManager())
        {
            const std::string label = (moveEntries.size() > 1) ? "Reorder Entities" : "Reorder Entity";
            cmd->AddCommand(CreateScope<ignite::EntityHierarchyMoveCommand>(scene.get(), std::move(moveEntries), label));
        }
    }
    scene->SetDirtyFlag(true);
    ignite::EditorHostLayer::BumpSceneRevision();
    return true;
}

IGN_API uint64_t Ignite_Scene_GroupInFolder(const uint64_t *uuids, uint32_t count)
{
    Ref<ignite::Scene> scene = helper::GetActiveScene();
    if (!scene || !uuids || count == 0)
        return 0;

    ignite::ScopedCommandTransaction tx("Group in Folder");
    ignite::Entity first = ignite::SceneManager::GetEntity(scene.get(), ignite::UUID(uuids[0]));
    const ignite::UUID targetParent = first.IsValid() ? first.GetComponent<ignite::IDComponent>().parent : ignite::UUID(0);
    const size_t insertIdx = first.IsValid() ? ignite::SceneManager::GetSiblingIndex(scene.get(), ignite::UUID(uuids[0])) : 0;

    ignite::Entity folder = ignite::SceneManager::CreateFolder(scene.get(), "Folder");
    if (!folder.IsValid())
        return 0;

    const ignite::UUID folderUUID = folder.GetUUID();
    ignite::SceneManager::MoveEntity(scene.get(), folderUUID, targetParent, insertIdx);

    std::vector<ignite::HierarchyMoveEntry> moveEntries;
    for (uint32_t i = 0; i < count; ++i)
    {
        const ignite::UUID uid(uuids[i]);
        if (uid == folderUUID || ignite::SceneManager::IsParent(scene.get(), folderUUID, uid))
            continue;
        ignite::Entity e = ignite::SceneManager::GetEntity(scene.get(), uid);
        if (!e.IsValid())
            continue;
        const ignite::UUID oldParent = e.GetComponent<ignite::IDComponent>().parent;
        const size_t oldIdx = ignite::SceneManager::GetSiblingIndex(scene.get(), uid);
        if (ignite::SceneManager::MoveEntity(scene.get(), uid, folderUUID, (std::numeric_limits<size_t>::max)()))
        {
            moveEntries.push_back({ uid, oldParent, oldIdx, folderUUID, ignite::SceneManager::GetSiblingIndex(scene.get(), uid) });
        }
    }

    if (!moveEntries.empty() && !scene->IsRunning())
    {
        if (auto *cmd = ignite::Application::GetCommandManager())
            cmd->AddCommand(CreateScope<ignite::EntityHierarchyMoveCommand>(scene.get(), std::move(moveEntries), "Group Entities"));
    }
    scene->SetDirtyFlag(true);
    ignite::EditorHostLayer::BumpSceneRevision();
    return static_cast<uint64_t>(folderUUID);
}

IGN_API bool Ignite_Scene_UngroupFolder(uint64_t folderUuid)
{
    Ref<ignite::Scene> scene = helper::GetActiveScene();
    if (!scene || folderUuid == 0)
        return false;

    const ignite::UUID folderId(folderUuid);
    ignite::Entity folder = ignite::SceneManager::GetEntity(scene.get(), folderId);
    if (!folder.IsValid())
        return false;

    const auto folderIdComp = folder.GetComponent<ignite::IDComponent>();
    if (!folderIdComp.IsInType(ignite::EntityType_Folder))
        return false;

    ignite::ScopedCommandTransaction tx("Ungroup Folder");
    const ignite::UUID targetParent = folderIdComp.parent;
    size_t insertCursor = ignite::SceneManager::GetSiblingIndex(scene.get(), folderId) + 1;
    std::vector<ignite::HierarchyMoveEntry> moveEntries;
    for (ignite::UUID childId : folderIdComp.children)
    {
        ignite::Entity child = ignite::SceneManager::GetEntity(scene.get(), childId);
        if (!child.IsValid())
            continue;
        const size_t oldIdx = ignite::SceneManager::GetSiblingIndex(scene.get(), childId);
        if (ignite::SceneManager::MoveEntity(scene.get(), childId, targetParent, insertCursor))
        {
            const size_t newIdx = ignite::SceneManager::GetSiblingIndex(scene.get(), childId);
            moveEntries.push_back({ childId, folderId, oldIdx, targetParent, newIdx });
            insertCursor = newIdx + 1;
        }
    }
    if (!moveEntries.empty() && !scene->IsRunning())
    {
        if (auto *cmd = ignite::Application::GetCommandManager())
            cmd->AddCommand(CreateScope<ignite::EntityHierarchyMoveCommand>(scene.get(), std::move(moveEntries), "Ungroup Folder Children"));
    }

    Ignite_Entity_Delete(folderUuid);
    scene->SetDirtyFlag(true);
    ignite::EditorHostLayer::BumpSceneRevision();
    return true;
}

IGN_API bool Ignite_Scene_ExtractMeshParts(uint64_t entityUuid)
{
    Ref<ignite::Scene> scene = helper::GetActiveScene();
    Ref<ignite::Project> project = ignite::Project::GetActive();
    if (!scene || entityUuid == 0)
        return false;

    ignite::Entity entity = ignite::SceneManager::GetEntity(scene.get(), ignite::UUID(entityUuid));
    if (!entity.IsValid())
        return false;

    const bool ok = ignite::SceneManager::DecomposeMeshEntity(scene.get(), entity, project.get());
    if (ok)
    {
        scene->SetDirtyFlag(true);
        ignite::EditorHostLayer::BumpSceneRevision();
    }
    return ok;
}

IGN_API uint64_t Ignite_Prefab_Instantiate(const char *assetPath, uint64_t parentUuid)
{
    Ref<ignite::Scene> scene = helper::GetActiveScene();
    Ref<ignite::Project> project = ignite::Project::GetActive();
    auto *am = ignite::AssetManager::GetInstance();
    if (!scene || !project || !am || !assetPath)
        return 0;

    ignite::AssetHandle h = ResolveAssetHandleByPath(project.get(), am, assetPath);
    if (h == ignite::AssetHandle(0))
        return 0;

    Ref<ignite::Prefab> prefab = am->GetAssetImmediate<ignite::Prefab>(h);
    if (!prefab)
        return 0;

    ignite::Entity parent{};
    if (parentUuid != 0)
        parent = ignite::SceneManager::GetEntity(scene.get(), ignite::UUID(parentUuid));

    ignite::Entity root = ignite::SceneManager::InstantiatePrefab(scene.get(), prefab, parent);
    if (!root.IsValid())
        return 0;

    scene->SetDirtyFlag(true);
    ignite::EditorHostLayer::BumpSceneRevision();
    return static_cast<uint64_t>(root.GetUUID());
}

IGN_API const char *Ignite_Prefab_CreateFromEntity(uint64_t entityUuid, const char *destDir)
{
    s_PrefabPathBuffer.clear();
    Ref<ignite::Scene> scene = helper::GetActiveScene();
    Ref<ignite::Project> project = ignite::Project::GetActive();
    auto *am = ignite::AssetManager::GetInstance();
    if (!scene || !project || !am || entityUuid == 0)
        return s_PrefabPathBuffer.c_str();

    ignite::Entity entity = ignite::SceneManager::GetEntity(scene.get(), ignite::UUID(entityUuid));
    if (!entity.IsValid())
        return s_PrefabPathBuffer.c_str();

    Ref<ignite::Prefab> prefab = ignite::Prefab::CreateFromEntity(entity, scene.get(), project.get());
    if (!prefab)
        return s_PrefabPathBuffer.c_str();

    const std::filesystem::path targetDir = (destDir && *destDir) ? std::filesystem::path(destDir) : project->GetAssetDirectory();
    if (!ignite::validation::IsPathContainedIn(targetDir, project->GetDirectory()))
    {
        SetLastError("Prefab destination directory must be inside the active project directory.");
        return s_PrefabPathBuffer.c_str();
    }
    const std::string baseName = ignite::AssetImporter::SanitizeAssetName(entity.GetName(), "Prefab");
    const std::filesystem::path fullPath = ignite::AssetImporter::BuildUniqueAssetPath(targetDir, baseName, ".ixprefab", am);

    if (!prefab->Serialize(fullPath))
        return s_PrefabPathBuffer.c_str();

    const std::filesystem::path relPath = project->GetProjectRelativeFilepath(fullPath);
    ignite::AssetMetaData meta;
    meta.filepath = relPath;
    meta.type = ignite::AssetType::Prefab;
    if (prefab->handle == ignite::AssetHandle(0))
        prefab->handle = ignite::AssetHandle();
    am->AssignMetaData(prefab->handle, meta);
    am->AssignAsset<ignite::Prefab>(prefab->handle, prefab);

    auto &pc = entity.AddOrReplaceComponent<ignite::PrefabComponent>();
    pc.prefabHandle = prefab->handle;
    pc.prefabEntityUUID = entity.GetUUID();
    pc.isRoot = true;

    s_PrefabPathBuffer = relPath.generic_string();
    scene->SetDirtyFlag(true);
    ignite::EditorHostLayer::BumpSceneRevision();
    return s_PrefabPathBuffer.c_str();
}

IGN_API bool Ignite_Prefab_Apply(uint64_t entityUuid)
{
    Ref<ignite::Scene> scene = helper::GetActiveScene();
    Ref<ignite::Project> project = ignite::Project::GetActive();
    if (!scene || !project || entityUuid == 0)
        return false;

    ignite::Entity entity = ignite::SceneManager::GetEntity(scene.get(), ignite::UUID(entityUuid));
    if (!entity.IsValid())
        return false;

    ignite::Entity root = ignite::SceneManager::FindPrefabInstanceRoot(scene.get(), entity);
    if (!root.IsValid())
        root = entity;

    ignite::SceneManager::ApplyPrefabChanges(root, scene.get(), project.get());
    ignite::EditorHostLayer::BumpSceneRevision();
    return true;
}

IGN_API bool Ignite_Prefab_Revert(uint64_t entityUuid)
{
    Ref<ignite::Scene> scene = helper::GetActiveScene();
    auto *am = ignite::AssetManager::GetInstance();
    if (!scene || !am || entityUuid == 0)
        return false;

    ignite::Entity entity = ignite::SceneManager::GetEntity(scene.get(), ignite::UUID(entityUuid));
    if (!entity.IsValid())
        return false;

    ignite::Entity root = ignite::SceneManager::FindPrefabInstanceRoot(scene.get(), entity);
    if (!root.IsValid())
        root = entity;
    if (!root.HasComponent<ignite::PrefabComponent>())
        return false;

    const ignite::AssetHandle h = root.GetComponent<ignite::PrefabComponent>().prefabHandle;
    if (h == ignite::AssetHandle(0))
        return false;

    Ref<ignite::Prefab> prefab = am->GetAssetImmediate<ignite::Prefab>(h);
    if (!prefab)
        return false;

    ignite::SceneManager::SyncPrefabInstancesInScene(scene.get(), h, prefab);
    scene->SetDirtyFlag(true);
    ignite::EditorHostLayer::BumpSceneRevision();
    return true;
}

IGN_API bool Ignite_Prefab_Unpack(uint64_t entityUuid)
{
    Ref<ignite::Scene> scene = helper::GetActiveScene();
    if (!scene || entityUuid == 0)
        return false;

    ignite::Entity entity = ignite::SceneManager::GetEntity(scene.get(), ignite::UUID(entityUuid));
    if (!entity.IsValid())
        return false;

    ignite::Entity root = ignite::SceneManager::FindPrefabInstanceRoot(scene.get(), entity);
    if (!root.IsValid())
        root = entity;

    const bool ok = ignite::SceneManager::UnpackPrefab(scene.get(), root);
    if (ok)
    {
        scene->SetDirtyFlag(true);
        ignite::EditorHostLayer::BumpSceneRevision();
    }
    return ok;
}

IGN_API bool Ignite_Camera_FocusSelected()
{
    return (s_EmbeddedApp && s_EmbeddedApp->GetEditorHostLayer())
        ? s_EmbeddedApp->GetEditorHostLayer()->FocusSelectedEntity() : false;
}

IGN_API void Ignite_Camera_SetViewPreset(int preset)
{
    if (s_EmbeddedApp && s_EmbeddedApp->GetEditorHostLayer())
        s_EmbeddedApp->GetEditorHostLayer()->SetCameraViewPreset(preset);
}

IGN_API const char *Ignite_Camera_GetSettingsJson()
{
    s_JsonResultBuffer = (s_EmbeddedApp && s_EmbeddedApp->GetEditorHostLayer())
        ? s_EmbeddedApp->GetEditorHostLayer()->GetCameraSettingsJson() : "{}";
    return s_JsonResultBuffer.c_str();
}

IGN_API bool Ignite_Camera_SetSettingsJson(const char *json)
{
    return (s_EmbeddedApp && s_EmbeddedApp->GetEditorHostLayer())
        ? s_EmbeddedApp->GetEditorHostLayer()->SetCameraSettingsJson(json) : false;
}

IGN_API bool Ignite_Camera_GetSettings(IgniteCameraSettings *outSettings)
{
    return (outSettings && s_EmbeddedApp && s_EmbeddedApp->GetEditorHostLayer())
        ? s_EmbeddedApp->GetEditorHostLayer()->GetCameraSettings(outSettings) : false;
}

IGN_API bool Ignite_Camera_SetSettings(const IgniteCameraSettings *settings)
{
    return (settings && s_EmbeddedApp && s_EmbeddedApp->GetEditorHostLayer())
        ? s_EmbeddedApp->GetEditorHostLayer()->SetCameraSettings(settings) : false;
}

IGN_API bool Ignite_Camera_ResetSettings()
{
    return (s_EmbeddedApp && s_EmbeddedApp->GetEditorHostLayer())
        ? s_EmbeddedApp->GetEditorHostLayer()->ResetCameraSettings() : false;
}

IGN_API uint64_t Ignite_Viewport_DropAsset(const char *assetPath, float /*screenX*/, float /*screenY*/)
{
    Ref<ignite::Scene> scene = helper::GetActiveScene();
    Ref<ignite::Project> project = ignite::Project::GetActive();
    auto *am = ignite::AssetManager::GetInstance();
    if (!scene || !project || !am || !assetPath || !*assetPath)
        return 0;

    std::filesystem::path rawPath(assetPath);
    std::string ext = rawPath.extension().string();
    std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    if (ext == ".ixscene")
    {
        std::filesystem::path openTarget = rawPath.is_absolute() ? rawPath : project->GetProjectFilepath(rawPath);
        if (s_EmbeddedApp)
            s_EmbeddedApp->SceneOpen(openTarget.string().c_str());
        return 0;
    }

    const ignite::AssetHandle handle = ResolveAssetHandleByPath(project.get(), am, assetPath);
    if (handle == ignite::AssetHandle(0))
        return 0;

    const auto &meta = am->GetMetaData(handle);
    if (meta.type == ignite::AssetType::Prefab)
    {
        return Ignite_Prefab_Instantiate(assetPath, 0);
    }
    if (meta.type == ignite::AssetType::StaticMesh)
    {
        Ref<ignite::StaticMesh> sm = am->GetAssetImmediate<ignite::StaticMesh>(handle);
        if (sm && sm->GetPrefabHandle() != ignite::AssetHandle(0))
        {
            if (Ref<ignite::Prefab> p = am->GetAssetImmediate<ignite::Prefab>(sm->GetPrefabHandle()))
            {
                ignite::Entity inst = ignite::SceneManager::InstantiatePrefab(scene.get(), p);
                if (inst.IsValid())
                {
                    scene->SetDirtyFlag(true);
                    ignite::EditorHostLayer::BumpSceneRevision();
                    return static_cast<uint64_t>(inst.GetUUID());
                }
            }
        }
        ignite::Entity e = ignite::SceneManager::CreateEmptyEntity(scene.get(), meta.filepath.stem().string());
        e.AddOrReplaceComponent<ignite::StaticMeshComponent>().handle = handle;
        scene->SetDirtyFlag(true);
        ignite::EditorHostLayer::BumpSceneRevision();
        return static_cast<uint64_t>(e.GetUUID());
    }
    if (meta.type == ignite::AssetType::SkeletalMesh)
    {
        Ref<ignite::SkeletalMesh> sm = am->GetAssetImmediate<ignite::SkeletalMesh>(handle);
        if (sm && sm->GetPrefabHandle() != ignite::AssetHandle(0))
        {
            if (Ref<ignite::Prefab> p = am->GetAssetImmediate<ignite::Prefab>(sm->GetPrefabHandle()))
            {
                ignite::Entity inst = ignite::SceneManager::InstantiatePrefab(scene.get(), p);
                if (inst.IsValid())
                {
                    scene->SetDirtyFlag(true);
                    ignite::EditorHostLayer::BumpSceneRevision();
                    return static_cast<uint64_t>(inst.GetUUID());
                }
            }
        }
        ignite::Entity e = ignite::SceneManager::CreateEmptyEntity(scene.get(), meta.filepath.stem().string());
        e.AddOrReplaceComponent<ignite::SkeletalMeshComponent>().handle = handle;
        scene->SetDirtyFlag(true);
        ignite::EditorHostLayer::BumpSceneRevision();
        return static_cast<uint64_t>(e.GetUUID());
    }
    if (meta.type == ignite::AssetType::VfxEffect)
    {
        ignite::Entity e = ignite::SceneManager::CreateEmptyEntity(scene.get(), meta.filepath.stem().string());
        auto &vfx = e.AddOrReplaceComponent<ignite::VfxEffectComponent>();
        vfx.effectHandle = handle;
        vfx.playOnStart = true;
        vfx.loop = true;
        scene->SetDirtyFlag(true);
        ignite::EditorHostLayer::BumpSceneRevision();
        return static_cast<uint64_t>(e.GetUUID());
    }
    if (meta.type == ignite::AssetType::Scene)
    {
        if (s_EmbeddedApp)
            s_EmbeddedApp->SceneOpen(project->GetProjectFilepath(meta.filepath).string().c_str());
        return 0;
    }
    return 0;
}

IGN_API bool Ignite_GameViewport_HasPrimaryCamera()
{
    Ref<ignite::Scene> scene = helper::GetActiveScene();
    return scene && scene->GetPrimaryCamera().IsValid();
}

IGN_API void Ignite_GameViewport_SetUsePrimaryCamera(bool enabled)
{
    if (s_EmbeddedApp && s_EmbeddedApp->GetEditorHostLayer())
        s_EmbeddedApp->GetEditorHostLayer()->SetUseGameCamera(enabled);
}

IGN_API bool Ignite_GameViewport_GetUsePrimaryCamera()
{
    return (s_EmbeddedApp && s_EmbeddedApp->GetEditorHostLayer())
        ? s_EmbeddedApp->GetEditorHostLayer()->GetUseGameCamera() : false;
}

IGN_API const char *Ignite_GameViewport_GetPrimaryCameraInfoJson()
{
    s_JsonResultBuffer = "{}";
    Ref<ignite::Scene> scene = helper::GetActiveScene();
    if (!scene)
        return s_JsonResultBuffer.c_str();

    ignite::Entity cam = scene->GetPrimaryCamera();
    if (!cam.IsValid() || !cam.HasComponent<ignite::CameraComponent>())
    {
        s_JsonResultBuffer = Json({ { "hasPrimaryCamera", false } }).dump();
        return s_JsonResultBuffer.c_str();
    }
    const auto &cc = cam.GetComponent<ignite::CameraComponent>();
    s_JsonResultBuffer = Json({
        { "hasPrimaryCamera", true },
        { "uuid", static_cast<uint64_t>(cam.GetUUID()) },
        { "name", cam.GetName() },
        { "fov", cc.camera.fov },
        { "aspectPreset", static_cast<int>(cc.camera.GetAspectRatioPreset()) },
        { "aspectRatio", cc.camera.GetAspectRatioValue() }
    }).dump();
    return s_JsonResultBuffer.c_str();
}

IGN_API void Ignite_GameViewport_SetActive(bool active)
{
    if (s_EmbeddedApp && s_EmbeddedApp->GetEditorHostLayer())
        s_EmbeddedApp->GetEditorHostLayer()->SetGameViewportActive(active);
}

IGN_API void Ignite_GameViewport_Resize(uint32_t width, uint32_t height)
{
    if (s_EmbeddedApp && s_EmbeddedApp->GetEditorHostLayer())
        s_EmbeddedApp->GetEditorHostLayer()->ResizeGameViewport(width, height);
}

IGN_API void Ignite_GameViewport_ResizeCamera(uint32_t width, uint32_t height)
{
    if (s_EmbeddedApp && s_EmbeddedApp->GetEditorHostLayer())
        s_EmbeddedApp->GetEditorHostLayer()->ResizeGameViewportCamera(width, height);
}

IGN_API void Ignite_GameViewport_InjectMouseMove(float x, float y, bool hovered)
{
    auto *activeInput = ignite::InputSystem::GetActiveSystem();
    const bool cursorLocked = activeInput && (
        activeInput->GetCursorMode() == ignite::CursorMode::Disabled ||
        activeInput->GetCursorMode() == ignite::CursorMode::Captured);
    if (cursorLocked)
    {
        // While cursor is locked/hidden, all camera rotation comes exclusively from
        // relative poll_delta() -> Ignite_GameViewport_InjectMouseDelta(). Ignore
        // absolute position moves so warp/click coordinates never inject phantom deltas.
        s_HasLastGameMouse = false;
        return;
    }

    ignite::InputSystem::SetGameplayMousePosition(x, y, hovered);
    if (hovered && ignite::InputSystem::IsGameplayInputEnabled())
    {
        if (activeInput && s_HasLastGameMouse)
        {
            activeInput->AddMouseDelta(x - s_LastGameMouseX, y - s_LastGameMouseY);
        }
        s_LastGameMouseX = x;
        s_LastGameMouseY = y;
        s_HasLastGameMouse = true;
    }
    else if (!hovered)
    {
        s_HasLastGameMouse = false;
    }

    if (s_EmbeddedApp && s_EmbeddedApp->GetEditorHostLayer())
    {
        if (auto sr = s_EmbeddedApp->GetEditorHostLayer()->GetSceneRenderer())
        {
            sr->SetGameplayWidgetMousePosition(
                static_cast<uint32_t>(std::max(0.0f, x)),
                static_cast<uint32_t>(std::max(0.0f, y)),
                hovered);
        }
    }
    ignite::GameUISystem::ProcessViewportMouseMove(x, y, hovered);
}

IGN_API bool Ignite_GameViewport_InjectMouseButton(int button, bool isDown, float x, float y)
{
    auto *activeInput = ignite::InputSystem::GetActiveSystem();
    const bool cursorLocked = activeInput && (
        activeInput->GetCursorMode() == ignite::CursorMode::Disabled ||
        activeInput->GetCursorMode() == ignite::CursorMode::Captured);
    if (cursorLocked)
    {
        // When locked/hidden, route clicks straight to gameplay without moving the
        // virtual pointer or letting clicks accidentally hit hidden HUD widgets.
        if (activeInput)
        {
            if (!isDown)
                activeInput->SetMouseButton(static_cast<MouseCode>(button), false);
            else if (ignite::InputSystem::IsGameplayInputEnabled())
                activeInput->SetMouseButton(static_cast<MouseCode>(button), true);
        }
        return false;
    }

    ignite::InputSystem::SetGameplayMousePosition(x, y, true);
    int rmlBtn = 0;
    if (button == 1) rmlBtn = 0;      // Left
    else if (button == 2) rmlBtn = 2; // Middle
    else if (button == 3) rmlBtn = 1; // Right
    const bool uiConsumed = ignite::GameUISystem::ProcessViewportMouseButton(rmlBtn, isDown, x, y);
    if (activeInput)
    {
        // Always forward button-up releases to prevent stuck firing/aiming when sliding over UI.
        if (!isDown)
            activeInput->SetMouseButton(static_cast<MouseCode>(button), false);
        else if (!uiConsumed && ignite::InputSystem::IsGameplayInputEnabled())
            activeInput->SetMouseButton(static_cast<MouseCode>(button), true);
    }
    return uiConsumed;
}

IGN_API bool Ignite_GameViewport_InjectMouseWheel(float dx, float dy)
{
    return ignite::GameUISystem::ProcessViewportMouseWheel(dx, dy);
}

IGN_API bool Ignite_GameViewport_GetSharedSurfaceInfo(IgniteSharedSurfaceInfo *outInfo)
{
    if (!outInfo)
        return false;
    ignite::DeviceManager *dm = ignite::DeviceManager::GetInstance();
    if (!dm)
        return false;

    ignite::DeviceManager::SharedSurfaceInfo info{};
    if (!dm->GetAuxSharedSurfaceInfo(1, info))
        return false;

    outInfo->sharedTextureHandle = info.sharedTextureHandle;
    outInfo->sharedFenceHandle = info.sharedFenceHandle;
    outInfo->fenceValue = info.fenceValue;
    outInfo->surfaceGeneration = info.surfaceGeneration;
    outInfo->width = info.width;
    outInfo->height = info.height;
    outInfo->dxgiFormat = info.dxgiFormat;
    outInfo->bufferIndex = info.bufferIndex;
    return true;
}

// ======================================
// M4 Render Settings, Scalability, Shaders & GI
// ======================================

IGN_API const char *Ignite_SceneRenderer_GetSettingsJson()
{
    s_JsonResultBuffer = (s_EmbeddedApp && s_EmbeddedApp->GetEditorHostLayer())
        ? s_EmbeddedApp->GetEditorHostLayer()->GetRenderSettingsJson() : "{}";
    return s_JsonResultBuffer.c_str();
}

IGN_API bool Ignite_SceneRenderer_SetSettingsJson(const char *json)
{
    return (s_EmbeddedApp && s_EmbeddedApp->GetEditorHostLayer())
        ? s_EmbeddedApp->GetEditorHostLayer()->SetRenderSettingsJson(json) : false;
}

IGN_API bool Ignite_SceneRenderer_GetSettings(IgniteRenderSettings *outSettings)
{
    return (outSettings && s_EmbeddedApp && s_EmbeddedApp->GetEditorHostLayer())
        ? s_EmbeddedApp->GetEditorHostLayer()->GetRenderSettings(outSettings) : false;
}

IGN_API bool Ignite_SceneRenderer_SetSettings(const IgniteRenderSettings *settings)
{
    return (settings && s_EmbeddedApp && s_EmbeddedApp->GetEditorHostLayer())
        ? s_EmbeddedApp->GetEditorHostLayer()->SetRenderSettings(settings) : false;
}

IGN_API bool Ignite_SceneRenderer_GetSCGISettings(IgniteSCGISettings *outSettings)
{
    return (outSettings && s_EmbeddedApp && s_EmbeddedApp->GetEditorHostLayer())
        ? s_EmbeddedApp->GetEditorHostLayer()->GetSCGISettings(outSettings) : false;
}

IGN_API bool Ignite_SceneRenderer_SetSCGISettings(const IgniteSCGISettings *settings)
{
    return (settings && s_EmbeddedApp && s_EmbeddedApp->GetEditorHostLayer())
        ? s_EmbeddedApp->GetEditorHostLayer()->SetSCGISettings(settings) : false;
}

IGN_API bool Ignite_SceneRenderer_GetVGeomSettings(IgniteVGeomSettings *outSettings)
{
    return (outSettings && s_EmbeddedApp && s_EmbeddedApp->GetEditorHostLayer())
        ? s_EmbeddedApp->GetEditorHostLayer()->GetVGeomSettings(outSettings) : false;
}

IGN_API bool Ignite_SceneRenderer_SetVGeomSettings(const IgniteVGeomSettings *settings)
{
    return (settings && s_EmbeddedApp && s_EmbeddedApp->GetEditorHostLayer())
        ? s_EmbeddedApp->GetEditorHostLayer()->SetVGeomSettings(settings) : false;
}

IGN_API int Ignite_SceneRenderer_GetRenderMode()
{
    return (s_EmbeddedApp && s_EmbeddedApp->GetEditorHostLayer())
        ? s_EmbeddedApp->GetEditorHostLayer()->GetRenderMode() : 0;
}

IGN_API bool Ignite_SceneRenderer_SetRenderMode(int renderMode)
{
    return (s_EmbeddedApp && s_EmbeddedApp->GetEditorHostLayer())
        ? s_EmbeddedApp->GetEditorHostLayer()->SetRenderMode(renderMode) : false;
}

IGN_API int Ignite_SceneRenderer_GetDebugShadowMode()
{
    return (s_EmbeddedApp && s_EmbeddedApp->GetEditorHostLayer())
        ? s_EmbeddedApp->GetEditorHostLayer()->GetDebugShadowMode() : 0;
}

IGN_API bool Ignite_SceneRenderer_SetDebugShadowMode(int debugShadow)
{
    return (s_EmbeddedApp && s_EmbeddedApp->GetEditorHostLayer())
        ? s_EmbeddedApp->GetEditorHostLayer()->SetDebugShadowMode(debugShadow) : false;
}

IGN_API bool Ignite_SceneRenderer_ApplyScalabilityPreset(int level)
{
    if (!s_EmbeddedApp || !s_EmbeddedApp->GetEditorHostLayer())
        return false;
    auto sr = s_EmbeddedApp->GetEditorHostLayer()->GetSceneRenderer();
    if (!sr)
        return false;
    sr->sceneRenderSettings.ApplyOverallScalability(static_cast<ignite::ScalabilityLevel>(std::clamp(level, 0, 3)));
    if (Ref<ignite::Scene> scene = helper::GetActiveScene())
        sr->sceneRenderSettings.SyncToScene(scene.get(), &s_EmbeddedApp->GetEditorHostLayer()->GetEditorCamera());
    return true;
}

IGN_API const char *Ignite_SceneRenderer_GetStatsJson()
{
    s_JsonResultBuffer = (s_EmbeddedApp && s_EmbeddedApp->GetEditorHostLayer())
        ? s_EmbeddedApp->GetEditorHostLayer()->GetRendererStatsJson() : "{}";
    return s_JsonResultBuffer.c_str();
}

IGN_API bool Ignite_SceneRenderer_GetStats(IgniteRenderStats *outStats)
{
    return (outStats && s_EmbeddedApp && s_EmbeddedApp->GetEditorHostLayer())
        ? s_EmbeddedApp->GetEditorHostLayer()->GetRendererStats(outStats) : false;
}

IGN_API const char *Ignite_Shader_ListJson()
{
    Json arr = Json::array();
    for (const auto &[key, shader] : ignite::Shader::GetShaderCache())
    {
        if (!shader) continue;
        arr.push_back({
            { "name", shader->GetName() },
            { "filename", key.filename },
            { "entry", key.entryName },
            { "type", static_cast<int>(key.shaderType) },
            { "valid", shader->IsValid() }
        });
    }
    s_JsonResultBuffer = arr.dump();
    return s_JsonResultBuffer.c_str();
}

IGN_API bool Ignite_Shader_Recompile(const char *nameOrPath)
{
    if (!nameOrPath || !*nameOrPath)
        return false;
    const std::string target(nameOrPath);
    for (auto &[key, shader] : ignite::Shader::GetShaderCache())
    {
        if (shader && (shader->GetName() == target || key.filename == target))
            return shader->Recompile();
    }
    return false;
}

IGN_API int Ignite_Shader_RecompileAll()
{
    int count = 0;
    for (auto &[key, shader] : ignite::Shader::GetShaderCache())
    {
        if (shader && shader->Recompile())
            ++count;
    }
    return count;
}

IGN_API bool Ignite_GI_StartBake()
{
    return (s_EmbeddedApp && s_EmbeddedApp->GetEditorHostLayer())
        ? s_EmbeddedApp->GetEditorHostLayer()->StartGIBake() : false;
}

IGN_API bool Ignite_GI_BakeReflectionProbes()
{
    return (s_EmbeddedApp && s_EmbeddedApp->GetEditorHostLayer())
        ? s_EmbeddedApp->GetEditorHostLayer()->BakeReflectionProbes() : false;
}

IGN_API bool Ignite_GI_ClearBakedData()
{
    return (s_EmbeddedApp && s_EmbeddedApp->GetEditorHostLayer())
        ? s_EmbeddedApp->GetEditorHostLayer()->ClearGIBakedData() : false;
}

IGN_API void Ignite_GI_CancelBake()
{
    if (s_EmbeddedApp && s_EmbeddedApp->GetEditorHostLayer())
        s_EmbeddedApp->GetEditorHostLayer()->CancelGIBake();
}

IGN_API const char *Ignite_GI_GetStatusJson()
{
    s_JsonResultBuffer = (s_EmbeddedApp && s_EmbeddedApp->GetEditorHostLayer())
        ? s_EmbeddedApp->GetEditorHostLayer()->GetGIStatusJson() : "{}";
    return s_JsonResultBuffer.c_str();
}

IGN_API bool Ignite_GI_GetStatus(IgniteGIStatus *outStatus)
{
    return (outStatus && s_EmbeddedApp && s_EmbeddedApp->GetEditorHostLayer())
        ? s_EmbeddedApp->GetEditorHostLayer()->GetGIStatus(outStatus) : false;
}

IGN_API float Ignite_Engine_GetLastFPS()
{
    const float avg = ignite::Application::GetAverageFrameTime();
    if (avg > 1e-5f)
        return 1.0f / avg;
    const float dt = ignite::Application::GetDeltaTime();
    return dt > 1e-5f ? (1.0f / dt) : 0.0f;
}

// ======================================
// M5 Project Settings, Asset Registry, Network & Undo History
// ======================================

IGN_API const char *Ignite_Project_GetSettingsJson()
{
    Ref<ignite::Project> project = ignite::Project::GetActive();
    if (!project)
    {
        s_JsonResultBuffer = "{}";
        return s_JsonResultBuffer.c_str();
    }
    const auto &info = project->GetInfo();
    const auto &phys = info.physicsSettings;
    const auto &srv = info.serverSettings;
    const auto &ed = info.editorSettings;
    const auto &nav = info.navigationSettings;

    Json layerNames = Json::array();
    Json masks = Json::array();
    for (uint32_t i = 0; i < ignite::physics::MAX_PHYSICS_LAYERS; ++i)
    {
        layerNames.push_back(phys.layerNames[i]);
        masks.push_back(phys.collisionMasks[i]);
    }

    s_JsonResultBuffer = Json({
        { "name", info.name },
        { "defaultSceneHandle", static_cast<uint64_t>(info.defaultSceneHandle) },
        { "physics", {
            { "gravity", Vec3Json(phys.gravity) },
            { "layerCount", phys.layerCount },
            { "layerNames", layerNames },
            { "collisionMasks", masks }
        }},
        { "server", {
            { "port", srv.port },
            { "tickRate", srv.tickRate },
            { "snapshotRate", srv.snapshotRate },
            { "maxClients", srv.maxClients },
            { "handshakeTimeoutSec", srv.handshakeTimeoutSec },
            { "chatMinIntervalSec", srv.chatMinIntervalSec },
            { "autoStart", srv.autoStart },
            { "defaultScene", srv.defaultScene }
        }},
        { "editor", {
            { "undoHistoryLimit", ed.undoHistoryLimit },
            { "recordSelectionUndo", ed.recordSelectionUndo }
        }},
        { "navigation", {
            { "defaultLayerMask", nav.defaultLayerMask },
            { "staticOnly", nav.staticOnly },
            { "skipSensors", nav.skipSensors },
            { "includeWithoutRigidbody", nav.includeWithoutRigidbody }
        }}
    }).dump();
    return s_JsonResultBuffer.c_str();
}

IGN_API bool Ignite_Project_SetSettingsJson(const char *json)
{
    Ref<ignite::Project> project = ignite::Project::GetActive();
    if (!project || !json || !*json)
        return false;

    try
    {
        auto j = Json::parse(json);
        auto &info = project->GetInfo();

        if (j.contains("physics") && j["physics"].is_object())
        {
            const auto &pj = j["physics"];
            auto &phys = info.physicsSettings;
            ReadVec3(pj, "gravity", phys.gravity);
            if (pj.contains("layerCount"))
                phys.layerCount = std::clamp(pj["layerCount"].get<uint32_t>(), 1u, ignite::physics::MAX_PHYSICS_LAYERS);
            if (pj.contains("layerNames") && pj["layerNames"].is_array())
            {
                for (size_t i = 0; i < std::min<size_t>(pj["layerNames"].size(), ignite::physics::MAX_PHYSICS_LAYERS); ++i)
                    phys.layerNames[i] = pj["layerNames"][i].get<std::string>();
            }
            if (pj.contains("collisionMasks") && pj["collisionMasks"].is_array())
            {
                for (size_t i = 0; i < std::min<size_t>(pj["collisionMasks"].size(), ignite::physics::MAX_PHYSICS_LAYERS); ++i)
                    phys.collisionMasks[i] = pj["collisionMasks"][i].get<uint32_t>();
            }
        }
        if (j.contains("server") && j["server"].is_object())
        {
            const auto &sj = j["server"];
            auto &srv = info.serverSettings;
            if (sj.contains("port")) srv.port = sj["port"].get<uint16_t>();
            if (sj.contains("tickRate")) srv.tickRate = std::max<uint16_t>(1, sj["tickRate"].get<uint16_t>());
            if (sj.contains("snapshotRate")) srv.snapshotRate = std::max<uint16_t>(1, sj["snapshotRate"].get<uint16_t>());
            if (sj.contains("maxClients")) srv.maxClients = std::clamp(sj["maxClients"].get<uint32_t>(), 1u, 256u);
            if (sj.contains("handshakeTimeoutSec")) srv.handshakeTimeoutSec = sj["handshakeTimeoutSec"].get<double>();
            if (sj.contains("chatMinIntervalSec")) srv.chatMinIntervalSec = sj["chatMinIntervalSec"].get<double>();
            if (sj.contains("autoStart")) srv.autoStart = sj["autoStart"].get<bool>();
            if (sj.contains("defaultScene")) srv.defaultScene = sj["defaultScene"].get<std::string>();
            if (auto *net = ignite::NetworkManager::GetInstance())
                net->SetServerSettings(srv);
        }
        if (j.contains("editor") && j["editor"].is_object())
        {
            const auto &ej = j["editor"];
            auto &ed = info.editorSettings;
            if (ej.contains("undoHistoryLimit"))
            {
                ed.undoHistoryLimit = std::clamp(ej["undoHistoryLimit"].get<uint32_t>(), 10u, 2000u);
                if (auto *cmd = ignite::Application::GetCommandManager())
                    cmd->GetSceneHistory().SetMaxHistory(ed.undoHistoryLimit);
            }
            if (ej.contains("recordSelectionUndo"))
                ed.recordSelectionUndo = ej["recordSelectionUndo"].get<bool>();
        }
        if (j.contains("navigation") && j["navigation"].is_object())
        {
            const auto &nj = j["navigation"];
            auto &nav = info.navigationSettings;
            if (nj.contains("defaultLayerMask"))
                nav.defaultLayerMask = nj["defaultLayerMask"].get<uint32_t>();
            if (nj.contains("staticOnly"))
                nav.staticOnly = nj["staticOnly"].get<bool>();
            if (nj.contains("skipSensors"))
                nav.skipSensors = nj["skipSensors"].get<bool>();
            if (nj.contains("includeWithoutRigidbody"))
                nav.includeWithoutRigidbody = nj["includeWithoutRigidbody"].get<bool>();
        }

        project->SetDirtyFlag(true);
        return true;
    }
    catch (...)
    {
        return false;
    }
}

IGN_API bool Ignite_Project_SetDefaultScene(uint64_t handle)
{
    Ref<ignite::Project> project = ignite::Project::GetActive();
    auto *am = ignite::AssetManager::GetInstance();
    if (!project || !am)
        return false;
    if (handle != 0)
    {
        const auto &meta = am->GetMetaData(ignite::AssetHandle(handle));
        if (meta.type != ignite::AssetType::Scene)
        {
            SetLastError("Default scene handle must reference a Scene asset.");
            return false;
        }
    }
    project->SetDefaultScene(ignite::AssetHandle(handle));
    project->SetDirtyFlag(true);
    return true;
}


IGN_API const char *Ignite_Network_GetStatsJson()
{
    auto *net = ignite::NetworkManager::GetInstance();
    if (!net)
    {
        s_JsonResultBuffer = "{}";
        return s_JsonResultBuffer.c_str();
    }
    const auto stats = net->GetStats();
    Json clientNames = Json::array();
    for (const auto &n : net->GetConnectedClientNames())
        clientNames.push_back(n);

    s_JsonResultBuffer = Json({
        { "isServer", net->IsServerRunning() },
        { "isConnected", net->IsConnected() },
        { "isConnecting", net->IsConnecting() },
        { "clientId", net->GetClientId() },
        { "clientCount", stats.clientCount },
        { "serverTick", net->GetServerTick() },
        { "rttMs", stats.rttMs },
        { "packetLossPct", stats.packetLossPercent },
        { "inKbps", stats.inKBytesPerSec },
        { "outKbps", stats.outKBytesPerSec },
        { "simLagMs", net->GetSimulationLagMs() },
        { "simLossPct", net->GetSimulationPacketLoss() },
        { "port", net->GetPort() },
        { "clients", clientNames }
    }).dump();
    return s_JsonResultBuffer.c_str();
}

IGN_API const char *Ignite_Network_GetChatJson()
{
    auto *net = ignite::NetworkManager::GetInstance();
    if (!net)
    {
        s_JsonResultBuffer = "[]";
        return s_JsonResultBuffer.c_str();
    }
    Json arr = Json::array();
    for (const auto &msg : net->GetChatHistory())
    {
        arr.push_back({
            { "senderId", msg.senderId },
            { "senderName", msg.senderName },
            { "text", msg.text }
        });
    }
    s_JsonResultBuffer = arr.dump();
    return s_JsonResultBuffer.c_str();
}

IGN_API bool Ignite_Network_Connect(const char *host, uint16_t port)
{
    auto *net = ignite::NetworkManager::GetInstance();
    return (net && host) ? net->Connect(host, port) : false;
}

IGN_API void Ignite_Network_Disconnect()
{
    if (auto *net = ignite::NetworkManager::GetInstance())
        net->Disconnect();
}

IGN_API bool Ignite_Network_StartServer(uint16_t port)
{
    auto *net = ignite::NetworkManager::GetInstance();
    if (!net) return false;
    return port > 0 ? net->StartServer(port) : net->StartServer();
}

IGN_API void Ignite_Network_StopServer()
{
    if (auto *net = ignite::NetworkManager::GetInstance())
        net->StopServer();
}

IGN_API bool Ignite_Network_SendChat(const char *message)
{
    auto *net = ignite::NetworkManager::GetInstance();
    if (!net || !message || !*message)
        return false;
    net->SendChat(message);
    return true;
}

IGN_API bool Ignite_Network_SetSimulation(float latencyMs, float packetLossPct, float /*jitterMs*/)
{
    auto *net = ignite::NetworkManager::GetInstance();
    if (!net)
        return false;
    net->SetSimulationSettings(static_cast<int>(latencyMs), packetLossPct);
    return true;
}

IGN_API const char *Ignite_Editor_GetUndoHistoryJson()
{
    auto *cmd = ignite::Application::GetCommandManager();
    if (!cmd)
    {
        s_JsonResultBuffer = "{}";
        return s_JsonResultBuffer.c_str();
    }
    const auto &hist = cmd->GetSceneHistory();
    Json undoArr = Json::array();
    for (const auto &c : hist.GetUndoStack())
        undoArr.push_back(c ? c->GetName() : "Command");
    Json redoArr = Json::array();
    for (const auto &c : hist.GetRedoStack())
        redoArr.push_back(c ? c->GetName() : "Command");

    s_JsonResultBuffer = Json({
        { "undoCount", hist.GetUndoCount() },
        { "redoCount", hist.GetRedoCount() },
        { "maxHistory", hist.GetMaxHistory() },
        { "memoryBytes", hist.GetEstimatedMemoryUsage() },
        { "undoStack", undoArr },
        { "redoStack", redoArr }
    }).dump();
    return s_JsonResultBuffer.c_str();
}

// ======================================
// M6 Thumbnails, Asset CRUD & Importer
// ======================================

IGN_API int Ignite_Asset_GetThumbnailRGBA(uint64_t handle, uint8_t *outPixels, int maxBytes, int *outWidth, int *outHeight)
{
    Ref<ignite::Project> project = ignite::Project::GetActive();
    auto *am = ignite::AssetManager::GetInstance();
    if (!project || !am || handle == 0)
        return -1;

    const ignite::AssetHandle h(handle);
    const auto &meta = am->GetMetaData(h);
    const bool isSceneThumb = (meta.type == ignite::AssetType::Scene);
    const bool isTextureThumb = (meta.type == ignite::AssetType::Texture);
    if (!isSceneThumb && !isTextureThumb && !ignite::ThumbnailGenerator::IsSupportedAssetType(meta.type))
        return -1;

    std::filesystem::path fullPath = meta.filepath.is_absolute()
        ? meta.filepath : project->GetProjectFilepath(meta.filepath);
    fullPath = fullPath.lexically_normal();

    const int64_t srcTs = ignite::ThumbnailGenerator::GetFileTimestamp(fullPath);
    const std::filesystem::path cachePath = ignite::ThumbnailGenerator::GetCacheFilepath(project.get(), h, fullPath);

    std::error_code ec;
    if (std::filesystem::exists(cachePath, ec))
    {
        ignite::ThumbnailBinaryData bin{};
        if (ignite::BinarySerializer::DeserializeThumbnail(cachePath, bin)
            && !bin.pixels.empty()
            && (bin.sourceTimestamp == srcTs || meta.type == ignite::AssetType::Scene))
        {
            const int bytesNeeded = static_cast<int>(bin.pixels.size());
            if (outWidth) *outWidth = static_cast<int>(bin.width);
            if (outHeight) *outHeight = static_cast<int>(bin.height);
            if (outPixels && maxBytes >= bytesNeeded)
            {
                std::memcpy(outPixels, bin.pixels.data(), static_cast<size_t>(bytesNeeded));
            }
            std::lock_guard<std::mutex> lock(s_ThumbPendingMutex);
            s_ThumbPendingHandles.erase(handle);
            return 1;
        }
    }

    if (isSceneThumb)
        return -1;

    {
        std::lock_guard<std::mutex> lock(s_ThumbPendingMutex);
        if (s_ThumbPendingHandles.contains(handle))
            return 0;
        s_ThumbPendingHandles.insert(handle);
    }

    if (isTextureThumb)
    {
        ignite::AssetWorker::SubmitBackgroundJob([handle, fullPath, cachePath, srcTs]()
        {
            constexpr int kChannels = 4;
            constexpr int kMaxDim = 128;
            int srcW = 0, srcH = 0, channelsOut = 0;
            std::vector<uint8_t> srcPixels;

            if (ignite::texture_utils::IsExrFile(fullPath))
            {
                nri::Format fmt = nri::Format::RGBA8_UNORM;
                ignite::texture_utils::LoadEXRTexture(fullPath, srcW, srcH, fmt, srcPixels);
            }
            else if (uint8_t *raw = stbi_load(fullPath.string().c_str(), &srcW, &srcH, &channelsOut, kChannels))
            {
                if (srcW > 0 && srcH > 0)
                {
                    const size_t totalBytes = static_cast<size_t>(srcW) * static_cast<size_t>(srcH) * kChannels;
                    srcPixels.assign(raw, raw + totalBytes);
                }
                stbi_image_free(raw);
            }

            if (srcW > 0 && srcH > 0
                && srcPixels.size() >= static_cast<size_t>(srcW) * static_cast<size_t>(srcH) * kChannels)
            {
                int destW = srcW;
                int destH = srcH;
                if (srcW > kMaxDim || srcH > kMaxDim)
                {
                    if (srcW >= srcH)
                    {
                        destW = kMaxDim;
                        destH = (std::max)(1, static_cast<int>(std::lround(static_cast<double>(srcH) * kMaxDim / srcW)));
                    }
                    else
                    {
                        destH = kMaxDim;
                        destW = (std::max)(1, static_cast<int>(std::lround(static_cast<double>(srcW) * kMaxDim / srcH)));
                    }
                }

                std::vector<uint8_t> destPixels;
                if (destW == srcW && destH == srcH)
                {
                    destPixels = std::move(srcPixels);
                }
                else
                {
                    destPixels.resize(static_cast<size_t>(destW) * static_cast<size_t>(destH) * kChannels);
                    ignite::texture_utils::DownSample(srcPixels.data(), destPixels.data(), srcW, srcH, destW, destH, kChannels);
                }

                ignite::ThumbnailBinaryData bin{};
                bin.width = static_cast<uint32_t>(destW);
                bin.height = static_cast<uint32_t>(destH);
                bin.channels = kChannels;
                bin.sourceTimestamp = srcTs;
                bin.assetHandle = handle;
                bin.pixels = std::move(destPixels);
                ignite::BinarySerializer::SerializeThumbnail(bin, cachePath);
            }

            std::lock_guard<std::mutex> lock(s_ThumbPendingMutex);
            s_ThumbPendingHandles.erase(handle);
        });
        return 0;
    }

    ignite::ThumbnailRequest req;
    req.handle = h;
    req.type = meta.type;
    req.assetPath = fullPath;
    req.cachePath = cachePath;
    req.size = 128;
    req.sourceTimestamp = srcTs;
    req.generation = ignite::ThumbnailGenerator::Get().GetGeneration();
    req.onComplete = [handle](Ref<ignite::Texture>) {
        std::lock_guard<std::mutex> lock(s_ThumbPendingMutex);
        s_ThumbPendingHandles.erase(handle);
    };
    ignite::ThumbnailGenerator::Get().RequestThumbnail(std::move(req));
    return 0;
}

IGN_API uint64_t Ignite_Asset_Create(const char *assetType, const char *destDir, const char *name)
{
    Ref<ignite::Project> project = ignite::Project::GetActive();
    auto *am = ignite::AssetManager::GetInstance();
    if (!project || !am || !assetType || !*assetType)
        return 0;

    const std::string kind(assetType);
    const std::filesystem::path targetDir = (destDir && *destDir)
        ? std::filesystem::path(destDir) : project->GetAssetDirectory();
    if (!ignite::validation::IsPathContainedIn(targetDir, project->GetDirectory()))
    {
        SetLastError("Destination directory must be inside the active project directory.");
        return 0;
    }
    const std::string fallbackStem = (name && *name) ? std::string(name) : ("New" + kind);

    auto finalizeAsset = [&](Ref<ignite::Asset> asset, ignite::AssetType type) -> uint64_t
    {
        const std::string ext = ignite::GetAssetExtensionFromType(type);
        const std::filesystem::path fullPath = ignite::AssetImporter::BuildUniqueAssetPath(targetDir, fallbackStem, ext, am);
        std::filesystem::create_directories(fullPath.parent_path());
        if (!asset || !asset->Serialize(fullPath))
            return 0;
        ignite::AssetMetaData meta;
        meta.filepath = project->GetProjectRelativeFilepath(fullPath);
        meta.type = type;
        if (asset->handle == ignite::AssetHandle(0))
            asset->handle = ignite::AssetHandle();
        am->AssignMetaData(asset->handle, meta);
        am->AssignAsset(asset->handle, asset);
        return static_cast<uint64_t>(asset->handle);
    };

    if (kind == "Material") return finalizeAsset(CreateRef<ignite::Material>(), ignite::AssetType::Material);
    if (kind == "Material2D") return finalizeAsset(CreateRef<ignite::Material2D>(), ignite::AssetType::Material2D);
    if (kind == "SpriteSheet") return finalizeAsset(CreateRef<ignite::SpriteSheet>(), ignite::AssetType::SpriteSheet);
    if (kind == "Animation2D") return finalizeAsset(ignite::Animation2D::Create(fallbackStem), ignite::AssetType::Animation2D);
    if (kind == "AnimatorController2D") return finalizeAsset(ignite::AnimatorController2D::Create(), ignite::AssetType::AnimatorController2D);
    if (kind == "AnimatorController") return finalizeAsset(ignite::AnimatorController::Create(), ignite::AssetType::AnimatorController);
    if (kind == "BlendSpace") return finalizeAsset(CreateRef<ignite::BlendSpace>(), ignite::AssetType::BlendSpace);
    if (kind == "AnimationMontage") return finalizeAsset(CreateRef<ignite::AnimationMontage>(), ignite::AssetType::AnimationMontage);
    if (kind == "LocomotionController") return finalizeAsset(CreateRef<ignite::LocomotionController>(), ignite::AssetType::LocomotionController);
    if (kind == "InputAction") return finalizeAsset(ignite::InputAction::Create(fallbackStem), ignite::AssetType::InputAction);
    if (kind == "InputMappingContext") return finalizeAsset(ignite::InputMappingContext::Create(fallbackStem), ignite::AssetType::InputMappingContext);
    if (kind == "VfxEffect") return finalizeAsset(CreateRef<ignite::VfxEffect>(), ignite::AssetType::VfxEffect);
    if (kind == "SoundCue") return finalizeAsset(ignite::SoundCue::Create(), ignite::AssetType::SoundCue);
    if (kind == "SurfaceAudioTable") return finalizeAsset(CreateRef<ignite::SurfaceAudioTable>(), ignite::AssetType::SurfaceAudioTable);
    if (kind == "AudioMixer")
    {
        const std::string ext = ignite::GetAssetExtensionFromType(ignite::AssetType::AudioMixer);
        const std::filesystem::path fullPath = ignite::AssetImporter::BuildUniqueAssetPath(targetDir, fallbackStem, ext, am);
        std::filesystem::create_directories(fullPath.parent_path());
        ignite::AudioMixer::Get().InitDefaultBuses();
        if (!ignite::AudioMixer::Get().SaveToFile(fullPath))
            return 0;
        ignite::AssetHandle h;
        ignite::AssetMetaData meta;
        meta.filepath = project->GetProjectRelativeFilepath(fullPath);
        meta.type = ignite::AssetType::AudioMixer;
        am->AssignMetaData(h, meta);
        return static_cast<uint64_t>(h);
    }
    if (kind == "Terrain")
    {
        auto ter = CreateRef<ignite::TerrainData>();
        ter->InitFlat(64, 100.0f, 50.0f);
        return finalizeAsset(ter, ignite::AssetType::Terrain);
    }
    if (kind == "Widget")
    {
        auto canvas = CreateRef<ignite::WidgetCanvas>(nullptr);
        return finalizeAsset(canvas, ignite::AssetType::Widget);
    }
    if (kind == "Scene")
    {
        const std::filesystem::path fullPath = ignite::AssetImporter::BuildUniqueAssetPath(
            targetDir, fallbackStem, ignite::GetAssetExtensionFromType(ignite::AssetType::Scene), am);
        std::filesystem::create_directories(fullPath.parent_path());
        Ref<ignite::Scene> sc = ignite::Scene::Create(project.get());
        ignite::SceneSerializer ser(sc, project.get());
        ser.Serialize(fullPath);
        const ignite::AssetHandle h = am->ImportAssetImmedate(fullPath);
        return static_cast<uint64_t>(h);
    }
    if (kind == "LuaScript")
    {
        const std::filesystem::path scriptsDir = project->GetScriptsDirectory();
        const std::filesystem::path scriptTarget = ignite::validation::IsPathContainedIn(targetDir, scriptsDir)
            ? targetDir : scriptsDir;
        std::error_code ec;
        std::filesystem::create_directories(scriptTarget, ec);
        const std::filesystem::path fullPath = ignite::AssetImporter::BuildUniqueAssetPath(
            scriptTarget, fallbackStem, ignite::GetAssetExtensionFromType(ignite::AssetType::LuaScript), am);
        project->CreateLuaScript(fullPath);
        return static_cast<uint64_t>(am->ImportAssetImmedate(fullPath));
    }
    if (kind == "CSharpScript")
    {
        const std::filesystem::path scriptsDir = project->GetScriptsDirectory();
        const std::filesystem::path scriptTarget = ignite::validation::IsPathContainedIn(targetDir, scriptsDir)
            ? targetDir : scriptsDir;
        std::error_code ec;
        std::filesystem::create_directories(scriptTarget, ec);
        const std::filesystem::path fullPath = ignite::AssetImporter::BuildUniqueAssetPath(
            scriptTarget, fallbackStem, ignite::GetAssetExtensionFromType(ignite::AssetType::CSharpScript), am);
        project->CreateCSharpScript(fullPath);
        return static_cast<uint64_t>(am->ImportAssetImmedate(fullPath));
    }
    return 0;
}

IGN_API uint64_t Ignite_Asset_Duplicate(uint64_t handle)
{
    Ref<ignite::Project> project = ignite::Project::GetActive();
    auto *am = ignite::AssetManager::GetInstance();
    if (!project || !am || handle == 0)
        return 0;

    const auto &meta = am->GetMetaData(ignite::AssetHandle(handle));
    const std::filesystem::path src = project->GetProjectFilepath(meta.filepath);
    std::error_code ec;
    if (!std::filesystem::exists(src, ec) || std::filesystem::is_directory(src, ec))
        return 0;

    const std::filesystem::path dst = ignite::AssetImporter::BuildUniqueAssetPath(
        src.parent_path(), src.stem().string() + "_Copy", src.extension().string(), am);
    if (!std::filesystem::copy_file(src, dst, std::filesystem::copy_options::overwrite_existing, ec))
        return 0;

    const std::filesystem::path srcMeta = src.string() + ".meta";
    if (std::filesystem::exists(srcMeta, ec))
    {
        std::filesystem::copy_file(srcMeta, dst.string() + ".meta", std::filesystem::copy_options::overwrite_existing, ec);
    }
    return static_cast<uint64_t>(am->ImportAssetImmedate(dst));
}

namespace
{
    void DetachDeletedAssetReferences(
        const Ref<ignite::Project> &project,
        ignite::AssetManager *am,
        uint64_t deletedHandle,
        ignite::AssetType deletedType)
    {
        if (!project || !am || deletedHandle == 0)
            return;

        if (deletedType != ignite::AssetType::Material
            && deletedType != ignite::AssetType::Texture
            && deletedType != ignite::AssetType::Material2D)
        {
            return;
        }

        const std::string decimalNeedle = std::to_string(deletedHandle);
        std::string rawNeedle(sizeof(uint64_t), '\0');
        std::memcpy(rawNeedle.data(), &deletedHandle, sizeof(uint64_t));

        auto findBoundedDecimal = [](const std::string &content, const std::string &needle) -> bool
        {
            size_t pos = 0;
            while ((pos = content.find(needle, pos)) != std::string::npos)
            {
                const bool leftOk = (pos == 0) || !std::isdigit(static_cast<unsigned char>(content[pos - 1]));
                const size_t end = pos + needle.size();
                const bool rightOk = (end >= content.size()) || !std::isdigit(static_cast<unsigned char>(content[end]));
                if (leftOk && rightOk)
                    return true;
                pos += 1;
            }
            return false;
        };

        auto fileContainsNeedle = [&](const std::filesystem::path &fullPath, bool isBinary) -> bool
        {
            std::error_code ec;
            if (!std::filesystem::exists(fullPath, ec) || ec || !std::filesystem::is_regular_file(fullPath, ec))
                return false;
            const uintmax_t maxBytes = isBinary ? (64ull * 1024ull * 1024ull) : (32ull * 1024ull * 1024ull);
            const uintmax_t fileSize = std::filesystem::file_size(fullPath, ec);
            if (ec || fileSize == 0 || fileSize > maxBytes)
                return false;
            std::ifstream in(fullPath, std::ios::binary);
            if (!in)
                return false;
            std::string buf;
            buf.resize(static_cast<size_t>(fileSize));
            in.read(buf.data(), static_cast<std::streamsize>(fileSize));
            if (in.gcount() <= 0)
                return false;
            buf.resize(static_cast<size_t>(in.gcount()));
            return isBinary ? (buf.find(rawNeedle) != std::string::npos) : findBoundedDecimal(buf, decimalNeedle);
        };

        auto saveAndNotify = [&](const Ref<ignite::Asset> &asset, ignite::AssetHandle h, const std::filesystem::path &fullPath)
        {
            am->SuppressWatchPath(fullPath, 1500);
            const bool saved = asset->Serialize(fullPath);
            if (saved)
            {
                asset->SetDirtyFlag(false);
                asset->NotifyChange();
            }
            ignite::ThumbnailGenerator::Get().InvalidateThumbnail(project.get(), h, fullPath);
            if (s_EmbeddedApp && s_EmbeddedApp->GetEditorHostLayer())
            {
                s_EmbeddedApp->GetEditorHostLayer()->NotifyAssetExternallyModified(static_cast<uint64_t>(h), saved);
            }
        };

        const ignite::AssetRegistrySnapshotData snapshot = am->GetAssetRegistrySnapshot();
        if (deletedType == ignite::AssetType::Material)
        {
            for (const auto &entry : snapshot.entries)
            {
                const uint64_t entryH = static_cast<uint64_t>(entry.handle);
                if (entryH == 0 || entryH == deletedHandle)
                    continue;
                if (entry.type != ignite::AssetType::StaticMesh && entry.type != ignite::AssetType::SkeletalMesh)
                    continue;

                const std::filesystem::path fullPath = project->GetProjectFilepath(entry.filepath);
                Ref<ignite::Asset> asset = am->TryGetAsset(entry.handle);
                if (!asset && !fileContainsNeedle(fullPath, /*isBinary=*/true))
                    continue;
                if (!asset)
                {
                    am->LoadAssetImmediate(entry.handle);
                    asset = am->TryGetAsset(entry.handle);
                }
                if (!asset)
                    continue;

                bool modified = false;
                if (entry.type == ignite::AssetType::StaticMesh)
                {
                    if (auto sm = asset->As<ignite::StaticMesh>())
                    {
                        for (auto &inst : sm->GetMeshInstances())
                        {
                            if (inst && static_cast<uint64_t>(inst->GetMaterialAssetHandle()) == deletedHandle)
                            {
                                inst->SetMaterial(ignite::AssetHandle(0));
                                modified = true;
                            }
                        }
                    }
                }
                else if (entry.type == ignite::AssetType::SkeletalMesh)
                {
                    if (auto sk = asset->As<ignite::SkeletalMesh>())
                    {
                        for (auto &inst : sk->GetMeshInstances())
                        {
                            if (inst && static_cast<uint64_t>(inst->GetMaterialAssetHandle()) == deletedHandle)
                            {
                                inst->SetMaterial(ignite::AssetHandle(0));
                                modified = true;
                            }
                        }
                    }
                }
                if (modified)
                {
                    saveAndNotify(asset, entry.handle, fullPath);
                }
            }

            if (Ref<ignite::Scene> scene = helper::GetActiveScene())
            {
                if (scene->registry)
                {
                    auto &reg = *scene->registry;
                    for (auto e : reg.view<ignite::StaticMeshComponent>())
                    {
                        auto &c = reg.get<ignite::StaticMeshComponent>(e);
                        for (auto &mh : c.materialOverrides)
                            if (static_cast<uint64_t>(mh) == deletedHandle) mh = ignite::AssetHandle(0);
                    }
                    for (auto e : reg.view<ignite::SkeletalMeshComponent>())
                    {
                        auto &c = reg.get<ignite::SkeletalMeshComponent>(e);
                        for (auto &mh : c.materialOverrides)
                            if (static_cast<uint64_t>(mh) == deletedHandle) mh = ignite::AssetHandle(0);
                    }
                    for (auto e : reg.view<ignite::TerrainComponent>())
                    {
                        auto &c = reg.get<ignite::TerrainComponent>(e);
                        if (static_cast<uint64_t>(c.materialHandle) == deletedHandle)
                            c.materialHandle = ignite::AssetHandle(0);
                    }
                }
            }
        }
        else if (deletedType == ignite::AssetType::Texture)
        {
            for (const auto &entry : snapshot.entries)
            {
                const uint64_t entryH = static_cast<uint64_t>(entry.handle);
                if (entryH == 0 || entryH == deletedHandle)
                    continue;
                if (entry.type != ignite::AssetType::Material && entry.type != ignite::AssetType::Material2D)
                    continue;

                const std::filesystem::path fullPath = project->GetProjectFilepath(entry.filepath);
                Ref<ignite::Asset> asset = am->TryGetAsset(entry.handle);
                if (!asset && !fileContainsNeedle(fullPath, /*isBinary=*/false))
                    continue;
                if (!asset)
                {
                    am->LoadAssetImmediate(entry.handle);
                    asset = am->TryGetAsset(entry.handle);
                }
                if (!asset)
                    continue;

                bool modified = false;
                if (entry.type == ignite::AssetType::Material)
                {
                    if (auto mat = asset->As<ignite::Material>())
                    {
                        auto clearTex = [&](ignite::AssetHandle &slot)
                        {
                            if (static_cast<uint64_t>(slot) == deletedHandle)
                            {
                                slot = ignite::AssetHandle(0);
                                modified = true;
                            }
                        };
                        clearTex(mat->baseColorTextureHandle);
                        clearTex(mat->normalTextureHandle);
                        clearTex(mat->metallicTextureHandle);
                        clearTex(mat->roughnessTextureHandle);
                        clearTex(mat->occlusionTextureHandle);
                        clearTex(mat->emissiveTextureHandle);
                        if (modified) mat->InvalidateBindingSet();
                    }
                }
                else if (entry.type == ignite::AssetType::Material2D)
                {
                    if (auto m2d = asset->As<ignite::Material2D>())
                    {
                        if (static_cast<uint64_t>(m2d->textureHandle) == deletedHandle)
                        {
                            m2d->textureHandle = ignite::AssetHandle(0);
                            modified = true;
                        }
                    }
                }
                if (modified)
                {
                    saveAndNotify(asset, entry.handle, fullPath);
                }
            }

            if (Ref<ignite::Scene> scene = helper::GetActiveScene())
            {
                if (scene->registry)
                {
                    auto &reg = *scene->registry;
                    for (auto e : reg.view<ignite::Sprite2DComponent>())
                    {
                        auto &c = reg.get<ignite::Sprite2DComponent>(e);
                        if (static_cast<uint64_t>(c.handle) == deletedHandle) c.handle = ignite::AssetHandle(0);
                    }
                    for (auto e : reg.view<ignite::WorldEnvironment>())
                    {
                        auto &c = reg.get<ignite::WorldEnvironment>(e);
                        if (static_cast<uint64_t>(c.hdrHandle) == deletedHandle) c.hdrHandle = ignite::AssetHandle(0);
                    }
                }
            }
        }
        else if (deletedType == ignite::AssetType::Material2D)
        {
            if (Ref<ignite::Scene> scene = helper::GetActiveScene())
            {
                if (scene->registry)
                {
                    auto &reg = *scene->registry;
                    for (auto e : reg.view<ignite::Sprite2DComponent>())
                    {
                        auto &c = reg.get<ignite::Sprite2DComponent>(e);
                        if (static_cast<uint64_t>(c.materialHandle) == deletedHandle) c.materialHandle = ignite::AssetHandle(0);
                    }
                    for (auto e : reg.view<ignite::TextComponent>())
                    {
                        auto &c = reg.get<ignite::TextComponent>(e);
                        if (static_cast<uint64_t>(c.material2dHandle) == deletedHandle) c.material2dHandle = ignite::AssetHandle(0);
                    }
                }
            }
        }
    }
}

IGN_API bool Ignite_Asset_Delete(uint64_t handle)
{
    Ref<ignite::Project> project = ignite::Project::GetActive();
    auto *am = ignite::AssetManager::GetInstance();
    if (!project || !am || handle == 0)
        return false;

    const auto meta = am->GetMetaData(ignite::AssetHandle(handle));
    const std::filesystem::path fullPath = project->GetProjectFilepath(meta.filepath);
    DetachDeletedAssetReferences(project, am, handle, meta.type);
    am->RemoveAsset(ignite::AssetHandle(handle));

    std::error_code ec;
    if (std::filesystem::exists(fullPath, ec))
        std::filesystem::remove(fullPath, ec);
    const std::filesystem::path metaFile = fullPath.string() + ".meta";
    if (std::filesystem::exists(metaFile, ec))
        std::filesystem::remove(metaFile, ec);
    project->SerializeAssetRegistry();
    ignite::EditorHostLayer::BumpSceneRevision();
    return true;
}

IGN_API bool Ignite_Asset_Rename(uint64_t handle, const char *newName)
{
    Ref<ignite::Project> project = ignite::Project::GetActive();
    auto *am = ignite::AssetManager::GetInstance();
    if (!project || !am || handle == 0 || !newName || !*newName)
        return false;

    const auto oldMeta = am->GetMetaData(ignite::AssetHandle(handle));
    const std::filesystem::path src = project->GetProjectFilepath(oldMeta.filepath);
    const std::string sanitized = ignite::AssetImporter::SanitizeAssetName(newName, "Asset");
    const std::filesystem::path dst = src.parent_path() / (sanitized + src.extension().string());

    std::error_code ec;
    if (!std::filesystem::exists(src, ec) || std::filesystem::exists(dst, ec))
        return false;

    std::filesystem::rename(src, dst, ec);
    if (ec) return false;

    const std::filesystem::path srcMeta = src.string() + ".meta";
    if (std::filesystem::exists(srcMeta, ec))
        std::filesystem::rename(srcMeta, dst.string() + ".meta", ec);

    ignite::AssetMetaData updated = oldMeta;
    updated.filepath = project->GetProjectRelativeFilepath(dst);
    am->AssignMetaData(ignite::AssetHandle(handle), updated);
    project->SerializeAssetRegistry();
    ignite::EditorHostLayer::BumpSceneRevision();
    return true;
}

IGN_API bool Ignite_Asset_Move(uint64_t handle, const char *destDir)
{
    Ref<ignite::Project> project = ignite::Project::GetActive();
    auto *am = ignite::AssetManager::GetInstance();
    if (!project || !am || handle == 0 || !destDir || !*destDir)
        return false;

    const auto oldMeta = am->GetMetaData(ignite::AssetHandle(handle));
    const std::filesystem::path src = project->GetProjectFilepath(oldMeta.filepath);
    const std::filesystem::path targetDir(destDir);
    if (!ignite::validation::IsPathContainedIn(targetDir, project->GetDirectory()))
    {
        SetLastError("Cannot move asset outside the active project directory.");
        return false;
    }
    const std::filesystem::path dst = targetDir / src.filename();

    std::error_code ec;
    if (!std::filesystem::exists(src, ec) || std::filesystem::exists(dst, ec))
        return false;

    std::filesystem::create_directories(targetDir, ec);
    std::filesystem::rename(src, dst, ec);
    if (ec) return false;

    const std::filesystem::path srcMeta = src.string() + ".meta";
    if (std::filesystem::exists(srcMeta, ec))
        std::filesystem::rename(srcMeta, dst.string() + ".meta", ec);

    ignite::AssetMetaData updated = oldMeta;
    updated.filepath = project->GetProjectRelativeFilepath(dst);
    am->AssignMetaData(ignite::AssetHandle(handle), updated);
    project->SerializeAssetRegistry();
    ignite::EditorHostLayer::BumpSceneRevision();
    return true;
}

IGN_API bool Ignite_Asset_RenamePath(const char *oldPath, const char *newPath)
{
    ClearLastError();
    Ref<ignite::Project> project = ignite::Project::GetActive();
    auto *am = ignite::AssetManager::GetInstance();
    if (!project || !am || !oldPath || !*oldPath || !newPath || !*newPath)
    {
        SetLastError("Active project and non-empty old/new paths are required.");
        return false;
    }

    const std::filesystem::path projectDir = project->GetDirectory().lexically_normal();
    const std::filesystem::path rawOld(oldPath);
    const std::filesystem::path rawNew(newPath);
    const std::filesystem::path src = (rawOld.is_absolute() ? rawOld : (projectDir / rawOld)).lexically_normal();
    const std::filesystem::path dst = (rawNew.is_absolute() ? rawNew : (projectDir / rawNew)).lexically_normal();

    if (!ignite::validation::IsPathContainedIn(src, projectDir)
        || !ignite::validation::IsPathContainedIn(dst, projectDir))
    {
        SetLastError("Cannot rename path outside the active project directory.");
        return false;
    }

    std::error_code ec;
    if (!std::filesystem::exists(src, ec) || ec)
    {
        SetLastError("Source path does not exist.");
        return false;
    }
    if (std::filesystem::exists(dst, ec) && !ec)
    {
        SetLastError("Destination path already exists.");
        return false;
    }

    const bool isDirectory = std::filesystem::is_directory(src, ec);
    const bool isRegularFile = std::filesystem::is_regular_file(src, ec);

    const std::filesystem::path oldRel = project->GetProjectRelativeFilepath(src).lexically_normal();
    const std::filesystem::path newRel = project->GetProjectRelativeFilepath(dst).lexically_normal();
    std::string oldRelStr = oldRel.generic_string();
    while (oldRelStr.size() > 1 && oldRelStr.back() == '/')
        oldRelStr.pop_back();
    auto normalizeKey = [](std::string key)
    {
        std::transform(key.begin(), key.end(), key.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        while (key.size() > 1 && key.back() == '/')
            key.pop_back();
        return key;
    };
    const std::string oldKey = normalizeKey(oldRelStr);
    const std::string oldPrefix = (oldKey == "/") ? "/" : (oldKey + "/");

    const ignite::AssetRegistry snapshot = am->GetAssetAssetRegistry();
    struct PendingRenameUpdate
    {
        ignite::AssetHandle handle;
        ignite::AssetMetaData oldMeta;
        ignite::AssetMetaData newMeta;
    };
    std::vector<PendingRenameUpdate> updates;
    for (const auto &[h, meta] : snapshot)
    {
        const std::filesystem::path metaRel = project->GetProjectRelativeFilepath(meta.filepath).lexically_normal();
        const std::string metaRelStr = metaRel.generic_string();
        const std::string metaKey = normalizeKey(metaRelStr);

        if (metaKey == oldKey)
        {
            ignite::AssetMetaData updated = meta;
            updated.filepath = newRel;
            updates.push_back({ h, meta, std::move(updated) });
        }
        else if (isDirectory && metaKey.rfind(oldPrefix, 0) == 0)
        {
            const std::filesystem::path suffix =
                (oldKey.size() + 1 <= metaRelStr.size())
                    ? std::filesystem::path(metaRelStr.substr(oldKey.size() + 1))
                    : metaRel.lexically_relative(oldRel);
            ignite::AssetMetaData updated = meta;
            updated.filepath = (newRel / suffix).lexically_normal();
            updates.push_back({ h, meta, std::move(updated) });
        }
    }

    am->SuppressWatchPath(src, 1000);
    am->SuppressWatchPath(dst, 1000);
    for (const auto &upd : updates)
    {
        am->SuppressWatchPath(project->GetProjectFilepath(upd.oldMeta.filepath), 1000);
        am->SuppressWatchPath(project->GetProjectFilepath(upd.newMeta.filepath), 1000);
    }

    std::filesystem::rename(src, dst, ec);
    if (ec)
    {
        SetLastError(std::string("Failed to rename path: ") + ec.message());
        return false;
    }

    if (isRegularFile)
    {
        const std::filesystem::path srcMeta = src.string() + ".meta";
        std::error_code metaEc;
        if (std::filesystem::exists(srcMeta, metaEc) && !metaEc)
        {
            const std::filesystem::path dstMeta = dst.string() + ".meta";
            am->SuppressWatchPath(srcMeta, 1000);
            am->SuppressWatchPath(dstMeta, 1000);
            std::filesystem::rename(srcMeta, dstMeta, metaEc);
        }
    }

    for (const auto &upd : updates)
    {
        am->AssignMetaData(upd.handle, upd.newMeta);
    }

    project->SerializeAssetRegistry();
    ignite::EditorHostLayer::BumpSceneRevision();
    return true;
}

IGN_API bool Ignite_Asset_Reimport(uint64_t handle)
{
    auto *am = ignite::AssetManager::GetInstance();
    if (!am || handle == 0)
        return false;
    am->ReloadAssetAsync(ignite::AssetHandle(handle));
    return true;
}

IGN_API bool Ignite_Asset_ExportToJsonFile(const char *assetPath, const char *outJsonPath)
{
    ClearLastError();
    if (!assetPath || !*assetPath || !outJsonPath || !*outJsonPath)
    {
        SetLastError("Asset path and output JSON path are required.");
        return false;
    }

    std::string err;
    if (!ignite::AssetJsonExporter::ExportToJsonFile(assetPath, outJsonPath, &err))
    {
        SetLastError(err);
        return false;
    }
    return true;
}

IGN_API const char *Ignite_Asset_ExportToJsonString(const char *assetPath)
{
    ClearLastError();
    s_JsonResultBuffer.clear();
    if (!assetPath || !*assetPath)
    {
        SetLastError("Asset path is required.");
        return s_JsonResultBuffer.c_str();
    }

    std::string err;
    if (!ignite::AssetJsonExporter::ExportToJson(assetPath, s_JsonResultBuffer, &err))
    {
        s_JsonResultBuffer.clear();
        SetLastError(err);
    }
    return s_JsonResultBuffer.c_str();
}

namespace
{
    bool BatchJsonValuesEqual(const Json &a, const Json &b)
    {
        if (a.type() != b.type())
        {
            if (a.is_number() && b.is_number())
                return std::abs(a.get<double>() - b.get<double>()) <= 1e-4;
            return false;
        }
        if (a.is_number_float())
        {
            return std::abs(a.get<double>() - b.get<double>()) <= 1e-4;
        }
        if (a.is_array())
        {
            if (a.size() != b.size())
                return false;
            for (size_t i = 0; i < a.size(); ++i)
            {
                if (!BatchJsonValuesEqual(a[i], b[i]))
                    return false;
            }
            return true;
        }
        return a == b;
    }

    Ref<ignite::Asset> LoadAssetForBatch(ignite::AssetManager *am, ignite::AssetHandle handle)
    {
        if (!am || handle == ignite::AssetHandle(0))
            return nullptr;
        Ref<ignite::Asset> asset = am->TryGetAsset(handle);
        if (!asset)
        {
            am->LoadAssetImmediate(handle);
            asset = am->TryGetAsset(handle);
        }
        return asset;
    }

    Json BuildBatchAssetProps(const Ref<ignite::Asset> &asset, ignite::AssetType type)
    {
        Json out = Json::object();
        if (!asset)
            return out;

        switch (type)
        {
        case ignite::AssetType::Material:
        {
            if (auto mat = asset->As<ignite::Material>())
            {
                const auto &g = mat->gpuData;
                out["materialType"] = static_cast<int>(mat->GetType());
                out["cullMode"] = static_cast<int>(mat->GetCullMode());
                out["baseColor"] = { g.baseColorFactor.x, g.baseColorFactor.y, g.baseColorFactor.z, g.baseColorFactor.w };
                out["emissiveColor"] = { g.emissiveFactor.x, g.emissiveFactor.y, g.emissiveFactor.z, g.emissiveFactor.w };
                out["metallic"] = g.metallicFactor;
                out["roughness"] = g.roughnessFactor;
                out["occlusionStrength"] = g.occlusionStrength;
                out["metallicChannel"] = g.metallicChannel;
                out["roughnessChannel"] = g.roughnessChannel;
                out["tiling"] = { g.tilingFactor.x, g.tilingFactor.y };
                out["baseWeight"] = g.baseWeight;
                out["specularWeight"] = g.specularWeight;
                out["specularIOR"] = g.specularIOR;
                out["specularAnisotropy"] = g.specularAnisotropy;
                out["coatWeight"] = g.coatWeight;
                out["coatRoughness"] = g.coatRoughness;
                out["coatIOR"] = g.coatIOR;
                out["coatColor"] = { g.coatColor.x, g.coatColor.y, g.coatColor.z, g.coatColor.w };
                out["subsurfaceWeight"] = g.subsurfaceWeight;
                out["subsurfaceScale"] = g.subsurfaceScale;
                out["subsurfaceColor"] = { g.subsurfaceColor.x, g.subsurfaceColor.y, g.subsurfaceColor.z, g.subsurfaceColor.w };
                out["transmissionWeight"] = g.transmissionWeight;
                out["transmissionDepth"] = g.transmissionDepth;
                out["fuzzWeight"] = g.fuzzWeight;
                out["fuzzRoughness"] = g.fuzzRoughness;
                out["fuzzColor"] = { g.fuzzColor.x, g.fuzzColor.y, g.fuzzColor.z, g.fuzzColor.w };
                out["emissionLuminance"] = g.emissionLuminance;
                out["alphaCutoff"] = g.alphaCutoff;
                out["normalScale"] = g.normalScale;
                out["baseColorTexture"] = static_cast<uint64_t>(mat->baseColorTextureHandle);
                out["normalTexture"] = static_cast<uint64_t>(mat->normalTextureHandle);
                out["metallicTexture"] = static_cast<uint64_t>(mat->metallicTextureHandle);
                out["roughnessTexture"] = static_cast<uint64_t>(mat->roughnessTextureHandle);
                out["occlusionTexture"] = static_cast<uint64_t>(mat->occlusionTextureHandle);
                out["emissiveTexture"] = static_cast<uint64_t>(mat->emissiveTextureHandle);
            }
            break;
        }
        case ignite::AssetType::Material2D:
        {
            if (auto m = asset->As<ignite::Material2D>())
            {
                out["material2DType"] = static_cast<int>(m->data.type);
                out["textureHandle"] = static_cast<uint64_t>(m->textureHandle);
                out["baseColor"] = { m->data.baseColor.x, m->data.baseColor.y, m->data.baseColor.z, m->data.baseColor.w };
                out["additiveColor"] = { m->data.additiveColor.x, m->data.additiveColor.y, m->data.additiveColor.z, m->data.additiveColor.w };
                out["tilingFactor"] = { m->data.tilingFactor.x, m->data.tilingFactor.y };
                out["flipX"] = m->data.flipX;
                out["flipY"] = m->data.flipY;
            }
            break;
        }
        case ignite::AssetType::StaticMesh:
        {
            if (auto sm = asset->As<ignite::StaticMesh>())
            {
                const auto &insts = sm->GetMeshInstances();
                uint64_t commonMat = 0;
                if (!insts.empty() && insts[0])
                {
                    commonMat = static_cast<uint64_t>(insts[0]->GetMaterialAssetHandle());
                    for (size_t i = 1; i < insts.size(); ++i)
                    {
                        if (!insts[i] || static_cast<uint64_t>(insts[i]->GetMaterialAssetHandle()) != commonMat)
                        {
                            commonMat = 0;
                            break;
                        }
                    }
                }
                out["allSubmeshMaterial"] = commonMat;
                out["autoGenerate"] = sm->GetLODSettings().autoGenerateLODs;
                out["lodCount"] = sm->GetLODSettings().lodCount;
                out["lodBias"] = sm->GetLODSettings().lodBias;
            }
            break;
        }
        case ignite::AssetType::SkeletalMesh:
        {
            if (auto sk = asset->As<ignite::SkeletalMesh>())
            {
                const auto &insts = sk->GetMeshInstances();
                uint64_t commonMat = 0;
                if (!insts.empty() && insts[0])
                {
                    commonMat = static_cast<uint64_t>(insts[0]->GetMaterialAssetHandle());
                    for (size_t i = 1; i < insts.size(); ++i)
                    {
                        if (!insts[i] || static_cast<uint64_t>(insts[i]->GetMaterialAssetHandle()) != commonMat)
                        {
                            commonMat = 0;
                            break;
                        }
                    }
                }
                out["allSubmeshMaterial"] = commonMat;
                out["skeletonHandle"] = static_cast<uint64_t>(sk->GetSkeletonHandle());
                out["animatorControllerHandle"] = static_cast<uint64_t>(sk->GetAnimatorHandle());
            }
            break;
        }
        case ignite::AssetType::Texture:
        {
            if (auto tex = asset->As<ignite::Texture>())
            {
                const ignite::TextureCreateInfo ci = tex->GetCreateInfo();
                out["flip"] = ci.flip;
                out["linearFilter"] = ci.samplerLinearFiltering;
                out["keepCpuData"] = ci.keepCpuData;
                out["keepInitialState"] = ci.keepInitialState;
                out["addressU"] = static_cast<int>(ci.samplerAddressU);
                out["addressV"] = static_cast<int>(ci.samplerAddressV);
                out["addressW"] = static_cast<int>(ci.samplerAddressW);
            }
            break;
        }
        default:
            break;
        }
        return out;
    }

    const char *BatchAssetTypeName(ignite::AssetType type)
    {
        switch (type)
        {
        case ignite::AssetType::Material: return "Material";
        case ignite::AssetType::Material2D: return "Material2D";
        case ignite::AssetType::StaticMesh: return "StaticMesh";
        case ignite::AssetType::SkeletalMesh: return "SkeletalMesh";
        case ignite::AssetType::Texture: return "Texture";
        default: return "Unsupported";
        }
    }
}

IGN_API const char *Ignite_Asset_GetBatchPropertiesJson(const uint64_t *handles, int count)
{
    Ref<ignite::Project> project = ignite::Project::GetActive();
    auto *am = ignite::AssetManager::GetInstance();
    if (!project || !am || !handles || count <= 0)
    {
        s_JsonResultBuffer = R"({"assetType":"Empty","count":0,"validCount":0,"assets":[],"common":{},"mixed":[],"sample":{}})";
        return s_JsonResultBuffer.c_str();
    }

    Json assetsArr = Json::array();
    std::vector<Json> perAssetProps;
    ignite::AssetType firstType = ignite::AssetType::Invalid;
    bool hasType = false;
    bool mixedTypes = false;
    int validCount = 0;

    for (int i = 0; i < count; ++i)
    {
        const uint64_t raw = handles[i];
        if (raw == 0)
            continue;
        const ignite::AssetHandle h(raw);
        const ignite::AssetMetaData meta = am->GetMetaData(h);
        if (meta.filepath.empty() || meta.type == ignite::AssetType::Invalid)
            continue;

        Ref<ignite::Asset> asset = LoadAssetForBatch(am, h);
        if (!asset)
            continue;

        assetsArr.push_back({
            { "handle", raw },
            { "name", meta.filepath.filename().string() },
            { "path", meta.filepath.generic_string() },
            { "type", BatchAssetTypeName(meta.type) }
        });

        ++validCount;
        if (!hasType)
        {
            firstType = meta.type;
            hasType = true;
        }
        else if (meta.type != firstType)
        {
            mixedTypes = true;
        }

        if (!mixedTypes)
        {
            Json props = BuildBatchAssetProps(asset, meta.type);
            if (!props.empty())
                perAssetProps.push_back(std::move(props));
        }
    }

    Json result = Json::object();
    result["count"] = count;
    result["validCount"] = validCount;
    result["assets"] = assetsArr;

    if (!hasType)
    {
        result["assetType"] = "Empty";
        result["common"] = Json::object();
        result["mixed"] = Json::array();
        result["sample"] = Json::object();
    }
    else if (mixedTypes)
    {
        result["assetType"] = "Mixed";
        result["common"] = Json::object();
        result["mixed"] = Json::array();
        result["sample"] = Json::object();
    }
    else
    {
        result["assetType"] = BatchAssetTypeName(firstType);
        Json common = Json::object();
        Json mixed = Json::array();
        Json sample = perAssetProps.empty() ? Json::object() : perAssetProps[0];

        if (!perAssetProps.empty())
        {
            for (auto &[key, val] : perAssetProps[0].items())
            {
                bool allEqual = true;
                for (size_t i = 1; i < perAssetProps.size(); ++i)
                {
                    if (!perAssetProps[i].contains(key) || !BatchJsonValuesEqual(val, perAssetProps[i][key]))
                    {
                        allEqual = false;
                        break;
                    }
                }
                if (allEqual)
                    common[key] = val;
                else
                    mixed.push_back(key);
            }
        }

        result["common"] = common;
        result["mixed"] = mixed;
        result["sample"] = sample;
    }

    s_JsonResultBuffer = result.dump();
    return s_JsonResultBuffer.c_str();
}

IGN_API int Ignite_Asset_BatchPatchAndSave(const uint64_t *handles, int count, const char *patchJson, bool saveToDisk)
{
    ClearLastError();
    Ref<ignite::Project> project = ignite::Project::GetActive();
    auto *am = ignite::AssetManager::GetInstance();
    if (!project || !am || !handles || count <= 0 || !patchJson || !*patchJson)
        return 0;

    Json j;
    try
    {
        j = Json::parse(patchJson);
    }
    catch (...)
    {
        SetLastError("Invalid batch patch JSON.");
        return 0;
    }
    if (!j.is_object())
        return 0;

    auto readV2 = [&j](const char *key, glm::vec2 &dst, bool &mutated)
    {
        if (j.contains(key) && j[key].is_array() && j[key].size() >= 2)
        {
            dst.x = j[key][0].get<float>();
            dst.y = j[key][1].get<float>();
            mutated = true;
        }
    };
    auto readV4 = [&j](const char *key, glm::vec4 &dst, bool &mutated)
    {
        if (j.contains(key) && j[key].is_array() && j[key].size() >= 4)
        {
            dst.x = j[key][0].get<float>();
            dst.y = j[key][1].get<float>();
            dst.z = j[key][2].get<float>();
            dst.w = j[key][3].get<float>();
            mutated = true;
        }
    };

    int updated = 0;
    for (int i = 0; i < count; ++i)
    {
        const uint64_t raw = handles[i];
        if (raw == 0)
            continue;
        const ignite::AssetHandle h(raw);
        const ignite::AssetMetaData meta = am->GetMetaData(h);
        if (meta.filepath.empty() || meta.type == ignite::AssetType::Invalid)
            continue;

        Ref<ignite::Asset> asset = LoadAssetForBatch(am, h);
        if (!asset)
            continue;

        bool mutated = false;
        switch (meta.type)
        {
        case ignite::AssetType::Material:
        {
            if (auto mat = asset->As<ignite::Material>())
            {
                auto &g = mat->gpuData;
                if (j.contains("materialType")) { mat->SetType(static_cast<ignite::MaterialType>(j["materialType"].get<int>())); mutated = true; }
                if (j.contains("cullMode")) { mat->SetCullMode(static_cast<nri::CullMode>(j["cullMode"].get<int>())); mutated = true; }
                readV4("baseColor", g.baseColorFactor, mutated);
                readV4("emissiveColor", g.emissiveFactor, mutated);
                readV4("coatColor", g.coatColor, mutated);
                readV4("subsurfaceColor", g.subsurfaceColor, mutated);
                readV4("fuzzColor", g.fuzzColor, mutated);
                readV2("tiling", g.tilingFactor, mutated);
                if (j.contains("metallic")) { g.metallicFactor = j["metallic"].get<float>(); mutated = true; }
                if (j.contains("roughness")) { g.roughnessFactor = j["roughness"].get<float>(); mutated = true; }
                if (j.contains("occlusionStrength")) { g.occlusionStrength = j["occlusionStrength"].get<float>(); mutated = true; }
                if (j.contains("metallicChannel")) { g.metallicChannel = j["metallicChannel"].get<int>(); mutated = true; }
                if (j.contains("roughnessChannel")) { g.roughnessChannel = j["roughnessChannel"].get<int>(); mutated = true; }
                if (j.contains("baseWeight")) { g.baseWeight = j["baseWeight"].get<float>(); mutated = true; }
                if (j.contains("specularWeight")) { g.specularWeight = j["specularWeight"].get<float>(); mutated = true; }
                if (j.contains("specularIOR")) { g.specularIOR = j["specularIOR"].get<float>(); mutated = true; }
                if (j.contains("specularAnisotropy")) { g.specularAnisotropy = j["specularAnisotropy"].get<float>(); mutated = true; }
                if (j.contains("coatWeight")) { g.coatWeight = j["coatWeight"].get<float>(); mutated = true; }
                if (j.contains("coatRoughness")) { g.coatRoughness = j["coatRoughness"].get<float>(); mutated = true; }
                if (j.contains("coatIOR")) { g.coatIOR = j["coatIOR"].get<float>(); mutated = true; }
                if (j.contains("subsurfaceWeight")) { g.subsurfaceWeight = j["subsurfaceWeight"].get<float>(); mutated = true; }
                if (j.contains("subsurfaceScale")) { g.subsurfaceScale = j["subsurfaceScale"].get<float>(); mutated = true; }
                if (j.contains("transmissionWeight")) { g.transmissionWeight = j["transmissionWeight"].get<float>(); mutated = true; }
                if (j.contains("transmissionDepth")) { g.transmissionDepth = j["transmissionDepth"].get<float>(); mutated = true; }
                if (j.contains("fuzzWeight")) { g.fuzzWeight = j["fuzzWeight"].get<float>(); mutated = true; }
                if (j.contains("fuzzRoughness")) { g.fuzzRoughness = j["fuzzRoughness"].get<float>(); mutated = true; }
                if (j.contains("emissionLuminance")) { g.emissionLuminance = j["emissionLuminance"].get<float>(); mutated = true; }
                if (j.contains("alphaCutoff")) { g.alphaCutoff = j["alphaCutoff"].get<float>(); mutated = true; }
                if (j.contains("normalScale")) { g.normalScale = j["normalScale"].get<float>(); mutated = true; }
                if (j.contains("baseColorTexture")) { mat->baseColorTextureHandle = ignite::AssetHandle(j["baseColorTexture"].get<uint64_t>()); mutated = true; }
                if (j.contains("normalTexture")) { mat->normalTextureHandle = ignite::AssetHandle(j["normalTexture"].get<uint64_t>()); mutated = true; }
                if (j.contains("metallicTexture")) { mat->metallicTextureHandle = ignite::AssetHandle(j["metallicTexture"].get<uint64_t>()); mutated = true; }
                if (j.contains("roughnessTexture")) { mat->roughnessTextureHandle = ignite::AssetHandle(j["roughnessTexture"].get<uint64_t>()); mutated = true; }
                if (j.contains("occlusionTexture")) { mat->occlusionTextureHandle = ignite::AssetHandle(j["occlusionTexture"].get<uint64_t>()); mutated = true; }
                if (j.contains("emissiveTexture")) { mat->emissiveTextureHandle = ignite::AssetHandle(j["emissiveTexture"].get<uint64_t>()); mutated = true; }
                if (mutated)
                    mat->InvalidateBindingSet();
            }
            break;
        }
        case ignite::AssetType::Material2D:
        {
            if (auto m = asset->As<ignite::Material2D>())
            {
                if (j.contains("material2DType")) { m->data.type = static_cast<ignite::Material2DType>(j["material2DType"].get<int>()); mutated = true; }
                if (j.contains("textureHandle")) { m->textureHandle = ignite::AssetHandle(j["textureHandle"].get<uint64_t>()); mutated = true; }
                readV4("baseColor", m->data.baseColor, mutated);
                readV4("additiveColor", m->data.additiveColor, mutated);
                readV2("tilingFactor", m->data.tilingFactor, mutated);
                if (j.contains("flipX")) { m->data.flipX = j["flipX"].get<bool>(); mutated = true; }
                if (j.contains("flipY")) { m->data.flipY = j["flipY"].get<bool>(); mutated = true; }
            }
            break;
        }
        case ignite::AssetType::StaticMesh:
        {
            if (auto sm = asset->As<ignite::StaticMesh>())
            {
                if (j.contains("allSubmeshMaterial"))
                {
                    const ignite::AssetHandle matH(j["allSubmeshMaterial"].get<uint64_t>());
                    for (auto &inst : sm->GetMeshInstances())
                    {
                        if (inst) inst->SetMaterial(matH);
                    }
                    mutated = true;
                }
                if (j.contains("autoGenerate")) { sm->GetLODSettings().autoGenerateLODs = j["autoGenerate"].get<bool>(); mutated = true; }
                if (j.contains("lodCount")) { sm->GetLODSettings().lodCount = std::clamp(j["lodCount"].get<uint32_t>(), 1u, 8u); mutated = true; }
                if (j.contains("lodBias")) { sm->GetLODSettings().lodBias = j["lodBias"].get<float>(); mutated = true; }
            }
            break;
        }
        case ignite::AssetType::SkeletalMesh:
        {
            if (auto sk = asset->As<ignite::SkeletalMesh>())
            {
                if (j.contains("allSubmeshMaterial"))
                {
                    const ignite::AssetHandle matH(j["allSubmeshMaterial"].get<uint64_t>());
                    for (auto &inst : sk->GetMeshInstances())
                    {
                        if (inst) inst->SetMaterial(matH);
                    }
                    mutated = true;
                }
                if (j.contains("skeletonHandle"))
                {
                    sk->SetSkeleton(ignite::AssetHandle(j["skeletonHandle"].get<uint64_t>()));
                    mutated = true;
                }
                if (j.contains("animatorControllerHandle"))
                {
                    sk->SetAnimator(ignite::AssetHandle(j["animatorControllerHandle"].get<uint64_t>()));
                    mutated = true;
                }
            }
            break;
        }
        case ignite::AssetType::Texture:
        {
            if (auto tex = asset->As<ignite::Texture>())
            {
                ignite::TextureCreateInfo ci = tex->GetCreateInfo();
                if (j.contains("flip")) { ci.flip = j["flip"].get<bool>(); mutated = true; }
                if (j.contains("linearFilter")) { ci.samplerLinearFiltering = j["linearFilter"].get<bool>(); mutated = true; }
                if (j.contains("keepCpuData")) { ci.keepCpuData = j["keepCpuData"].get<bool>(); mutated = true; }
                if (j.contains("keepInitialState")) { ci.keepInitialState = j["keepInitialState"].get<bool>(); mutated = true; }
                if (j.contains("addressU")) { ci.samplerAddressU = static_cast<nri::AddressMode>(j["addressU"].get<int>()); mutated = true; }
                if (j.contains("addressV")) { ci.samplerAddressV = static_cast<nri::AddressMode>(j["addressV"].get<int>()); mutated = true; }
                if (j.contains("addressW")) { ci.samplerAddressW = static_cast<nri::AddressMode>(j["addressW"].get<int>()); mutated = true; }
                if (mutated)
                    tex->SetCreateInfo(ci);
            }
            break;
        }
        default:
            break;
        }

        const bool forceSave = saveToDisk && j.empty();
        if (!mutated && !forceSave)
            continue;

        const std::filesystem::path fullPath = project->GetProjectFilepath(meta.filepath);
        bool saved = false;
        if (meta.type == ignite::AssetType::Texture)
        {
            if (saveToDisk)
            {
                const std::filesystem::path metaPath = ignite::Texture::GetMetaPath(project.get(), meta);
                am->SuppressWatchPath(metaPath, 1500);
                if (auto tex = asset->As<ignite::Texture>())
                {
                    saved = ignite::Texture::SerializeMetaFile(metaPath, h, tex->GetCreateInfo());
                    if (saved)
                    {
                        tex->SetDirtyFlag(false);
                        am->ReloadAssetAsync(h);
                    }
                }
            }
            else
            {
                asset->SetDirtyFlag(true);
            }
        }
        else if (saveToDisk)
        {
            am->SuppressWatchPath(fullPath, 1500);
            saved = asset->Serialize(fullPath);
            if (saved)
            {
                asset->SetDirtyFlag(false);
                asset->NotifyChange();
            }
        }
        else
        {
            asset->SetDirtyFlag(true);
        }

        ignite::ThumbnailGenerator::Get().InvalidateThumbnail(project.get(), h, fullPath);
        if (s_EmbeddedApp && s_EmbeddedApp->GetEditorHostLayer())
        {
            s_EmbeddedApp->GetEditorHostLayer()->NotifyAssetExternallyModified(raw, saved);
        }
        ++updated;
    }

    if (updated > 0)
    {
        ignite::EditorHostLayer::BumpSceneRevision();
    }
    return updated;
}

IGN_API const char *Ignite_Asset_FindReferencesJson(const uint64_t *handles, int count)
{
    Ref<ignite::Project> project = ignite::Project::GetActive();
    auto *am = ignite::AssetManager::GetInstance();
    if (!project || !am || !handles || count <= 0)
    {
        s_JsonResultBuffer = R"({"totalReferences":0,"items":[]})";
        return s_JsonResultBuffer.c_str();
    }

    struct TargetInfo
    {
        uint64_t handle = 0;
        std::string decimal;
        std::string rawBytes;
        std::string name;
        std::string path;
    };

    struct RefEntry
    {
        uint64_t handle = 0;
        std::string name;
        std::string path;
        std::string type;
    };

    std::unordered_set<uint64_t> targetSet;
    std::vector<TargetInfo> targets;
    targets.reserve(static_cast<size_t>(count));

    for (int i = 0; i < count; ++i)
    {
        const uint64_t raw = handles[i];
        if (raw == 0 || !targetSet.insert(raw).second)
            continue;
        const ignite::AssetMetaData meta = am->GetMetaData(ignite::AssetHandle(raw));
        TargetInfo info;
        info.handle = raw;
        info.decimal = std::to_string(raw);
        info.rawBytes.resize(sizeof(uint64_t));
        std::memcpy(info.rawBytes.data(), &raw, sizeof(uint64_t));
        info.path = meta.filepath.generic_string();
        info.name = meta.filepath.filename().string();
        if (info.name.empty())
            info.name = info.decimal;
        targets.push_back(std::move(info));
    }

    if (targets.empty())
    {
        s_JsonResultBuffer = R"({"totalReferences":0,"items":[]})";
        return s_JsonResultBuffer.c_str();
    }

    std::unordered_map<uint64_t, std::vector<RefEntry>> refMap;
    std::unordered_set<std::string> seenPairs;
    auto addRef = [&](uint64_t targetH, const RefEntry &ref, const std::string &dedupKey)
    {
        std::string pairKey = std::to_string(targetH) + "|" + dedupKey;
        if (seenPairs.insert(std::move(pairKey)).second)
        {
            refMap[targetH].push_back(ref);
        }
    };

    auto toLower = [](std::string s)
    {
        std::transform(s.begin(), s.end(), s.begin(), [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
        return s;
    };

    auto isTextAssetExt = [](const std::string &ext)
    {
        return ext == ".ixscene" || ext == ".ixprefab" || ext == ".ixmat" || ext == ".ixmat2d"
            || ext == ".ac" || ext == ".ac2d" || ext == ".bsp" || ext == ".mtg"
            || ext == ".ixloco" || ext == ".ixenv" || ext == ".ixsp" || ext == ".anim2d"
            || ext == ".ixso" || ext == ".wdgt" || ext == ".ixworld" || ext == ".ter";
    };

    auto isBinaryAssetExt = [](const std::string &ext)
    {
        return ext == ".mesh" || ext == ".skmesh" || ext == ".ixanim" || ext == ".ixskel";
    };

    auto findBoundedDecimal = [](const std::string &content, const std::string &needle) -> bool
    {
        size_t pos = 0;
        while ((pos = content.find(needle, pos)) != std::string::npos)
        {
            const bool leftOk = (pos == 0) || !std::isdigit(static_cast<unsigned char>(content[pos - 1]));
            const size_t end = pos + needle.size();
            const bool rightOk = (end >= content.size()) || !std::isdigit(static_cast<unsigned char>(content[end]));
            if (leftOk && rightOk)
                return true;
            pos += 1;
        }
        return false;
    };

    auto assetTypeLabel = [](ignite::AssetType t) -> std::string
    {
        const uint32_t idx = static_cast<uint32_t>(t);
        if (idx < std::size(ignite::kAssetTypeNames))
            return std::string(ignite::kAssetTypeNames[idx]);
        return "Asset";
    };

    // 1. Scan registered project assets on disk
    const ignite::AssetRegistrySnapshotData snapshot = am->GetAssetRegistrySnapshot();
    for (const auto &entry : snapshot.entries)
    {
        const uint64_t entryH = static_cast<uint64_t>(entry.handle);
        if (entryH == 0 || targetSet.contains(entryH))
            continue;

        const std::filesystem::path relPath(entry.filepath);
        const std::string ext = toLower(relPath.extension().string());
        const bool scanText = isTextAssetExt(ext);
        const bool scanBin = isBinaryAssetExt(ext);
        if (!scanText && !scanBin)
            continue;

        const std::filesystem::path fullPath = project->GetProjectFilepath(relPath);
        std::error_code ec;
        if (!std::filesystem::exists(fullPath, ec) || ec || !std::filesystem::is_regular_file(fullPath, ec))
            continue;

        const uintmax_t maxBytes = scanText ? (32ull * 1024ull * 1024ull) : (64ull * 1024ull * 1024ull);
        const uintmax_t fileSize = std::filesystem::file_size(fullPath, ec);
        if (ec || fileSize == 0 || fileSize > maxBytes)
            continue;

        std::string buf;
        const bool isIgniteBin = scanText && ignite::IsIgniteBinaryFile(fullPath);
        bool isDecodedJson = false;
        if (isIgniteBin)
        {
            ignite::IgniteAssetHeader hdr{};
            if (ignite::PeekAssetHeader(fullPath, hdr) && (hdr.flags & IGN_ASSET_FLAG_CBOR_PAYLOAD) != 0)
            {
                const ignite::JsonNode decoded = ignite::Serializer::Deserialize(fullPath);
                if (!decoded)
                    continue;
                buf = decoded.GetJson().dump();
                isDecodedJson = true;
            }
            else if (ext == ".ter")
            {
                if (!ignite::AssetJsonExporter::ExportToJson(fullPath, buf))
                    continue;
                isDecodedJson = true;
            }
        }

        if (!isDecodedJson)
        {
            std::ifstream in(fullPath, std::ios::binary);
            if (!in)
                continue;

            buf.resize(static_cast<size_t>(fileSize));
            in.read(buf.data(), static_cast<std::streamsize>(fileSize));
            if (in.gcount() <= 0)
                continue;
            buf.resize(static_cast<size_t>(in.gcount()));
        }

        const std::string relStr = relPath.generic_string();
        const std::string nameStr = relPath.filename().string();
        const std::string typeStr = assetTypeLabel(entry.type);

        for (const auto &t : targets)
        {
            const bool matched = (scanText && (!isIgniteBin || isDecodedJson))
                ? findBoundedDecimal(buf, t.decimal)
                : (buf.find(t.rawBytes) != std::string::npos);
            if (matched)
            {
                addRef(t.handle, { entryH, nameStr, relStr, typeStr }, relStr);
            }
        }
    }

    // 2. Scan currently active scene in memory for unsaved references
    if (Ref<ignite::Scene> scene = helper::GetActiveScene())
    {
        if (scene->registry)
        {
        auto &reg = *scene->registry;
        auto checkEntity = [&](entt::entity e, uint64_t h)
        {
            if (h == 0 || !targetSet.contains(h))
                return;
            std::string entName = "Entity";
            if (auto *id = reg.try_get<ignite::IDComponent>(e))
                entName = id->name;
            const std::string label = "Active Scene (" + entName + ")";
            addRef(h, { 0, label, "Active Scene", "Scene" }, label);
        };

        for (auto e : reg.view<ignite::StaticMeshComponent>())
        {
            const auto &c = reg.get<ignite::StaticMeshComponent>(e);
            checkEntity(e, static_cast<uint64_t>(c.handle));
            for (const auto &mh : c.materialOverrides)
                checkEntity(e, static_cast<uint64_t>(mh));
        }
        for (auto e : reg.view<ignite::SkeletalMeshComponent>())
        {
            const auto &c = reg.get<ignite::SkeletalMeshComponent>(e);
            checkEntity(e, static_cast<uint64_t>(c.handle));
            checkEntity(e, static_cast<uint64_t>(c.runtimeAnimatorHandle));
            for (const auto &mh : c.materialOverrides)
                checkEntity(e, static_cast<uint64_t>(mh));
        }
        for (auto e : reg.view<ignite::Sprite2DComponent>())
        {
            const auto &c = reg.get<ignite::Sprite2DComponent>(e);
            checkEntity(e, static_cast<uint64_t>(c.handle));
            checkEntity(e, static_cast<uint64_t>(c.materialHandle));
        }
        for (auto e : reg.view<ignite::AudioSourceComponent>())
        {
            checkEntity(e, static_cast<uint64_t>(reg.get<ignite::AudioSourceComponent>(e).handle));
        }
        for (auto e : reg.view<ignite::WorldEnvironment>())
        {
            checkEntity(e, static_cast<uint64_t>(reg.get<ignite::WorldEnvironment>(e).hdrHandle));
        }
        for (auto e : reg.view<ignite::PrefabComponent>())
        {
            checkEntity(e, static_cast<uint64_t>(reg.get<ignite::PrefabComponent>(e).prefabHandle));
        }
        for (auto e : reg.view<ignite::WidgetComponent>())
        {
            checkEntity(e, static_cast<uint64_t>(reg.get<ignite::WidgetComponent>(e).widgetHandle));
        }
        for (auto e : reg.view<ignite::LuaScriptComponent>())
        {
            checkEntity(e, static_cast<uint64_t>(reg.get<ignite::LuaScriptComponent>(e).scriptHandle));
        }
        for (auto e : reg.view<ignite::TerrainComponent>())
        {
            const auto &c = reg.get<ignite::TerrainComponent>(e);
            checkEntity(e, static_cast<uint64_t>(c.heightmapHandle));
            checkEntity(e, static_cast<uint64_t>(c.materialHandle));
        }
        for (auto e : reg.view<ignite::TextComponent>())
        {
            const auto &c = reg.get<ignite::TextComponent>(e);
            checkEntity(e, static_cast<uint64_t>(c.fontHandle));
            checkEntity(e, static_cast<uint64_t>(c.material2dHandle));
        }
        for (auto e : reg.view<ignite::Animator2DComponent>())
        {
            checkEntity(e, static_cast<uint64_t>(reg.get<ignite::Animator2DComponent>(e).controllerHandle));
        }
        }
    }

    size_t totalReferences = 0;
    Json items = Json::array();
    for (const auto &t : targets)
    {
        auto it = refMap.find(t.handle);
        if (it == refMap.end() || it->second.empty())
            continue;
        Json refArr = Json::array();
        for (const auto &r : it->second)
        {
            refArr.push_back({
                { "handle", r.handle },
                { "name", r.name },
                { "path", r.path },
                { "type", r.type }
            });
            ++totalReferences;
        }
        items.push_back({
            { "handle", t.handle },
            { "name", t.name },
            { "path", t.path },
            { "referencedBy", refArr }
        });
    }

    Json out = {
        { "totalReferences", totalReferences },
        { "items", items }
    };
    s_JsonResultBuffer = out.dump();
    return s_JsonResultBuffer.c_str();
}

IGN_API bool Ignite_Asset_CreateFolder(const char *parentDir, const char *name)
{
    Ref<ignite::Project> project = ignite::Project::GetActive();
    if (!project || !name || !*name)
        return false;

    const std::filesystem::path base = (parentDir && *parentDir)
        ? std::filesystem::path(parentDir) : project->GetAssetDirectory();
    if (!ignite::validation::IsPathContainedIn(base, project->GetDirectory()))
    {
        SetLastError("Cannot create folder outside the active project directory.");
        return false;
    }
    std::filesystem::path target = base / ignite::AssetImporter::SanitizeAssetName(name, "NewFolder");
    int suffix = 1;
    std::error_code ec;
    while (std::filesystem::exists(target, ec))
    {
        target = base / (ignite::AssetImporter::SanitizeAssetName(name, "NewFolder") + "_" + std::to_string(suffix++));
    }
    return std::filesystem::create_directories(target, ec);
}

IGN_API bool Ignite_Asset_DeleteFolder(const char *folderPath)
{
    Ref<ignite::Project> project = ignite::Project::GetActive();
    if (!project || !folderPath || !*folderPath)
    {
        SetLastError("No active project or empty folder path.");
        return false;
    }
    const std::filesystem::path target(folderPath);
    if (!ignite::validation::IsPathContainedIn(target, project->GetDirectory()))
    {
        SetLastError("Refused to delete folder outside the active project directory.");
        return false;
    }
    std::error_code eqEc;
    if (std::filesystem::equivalent(target, project->GetDirectory(), eqEc) ||
        std::filesystem::equivalent(target, project->GetAssetDirectory(), eqEc))
    {
        SetLastError("Cannot delete the project root or Assets root directory.");
        return false;
    }
    std::error_code ec;
    return std::filesystem::remove_all(target, ec) > 0 && !ec;
}

static std::string InspectMeshFileInternal(const char *filepath)
{
    if (!filepath || !*filepath)
        return "{}";

    const std::filesystem::path p(filepath);
    std::string ext = p.extension().string();
    std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });

    static std::mutex s_InspectMutex;
    ignite::MeshAssetInspection insp{};
    if (ext == ".gltf" || ext == ".glb")
        insp = ignite::GLTFMeshLoader::InspectFile(filepath);
    else if (ext == ".fbx")
    {
        std::lock_guard<std::mutex> lock(s_InspectMutex);
        insp = ignite::FBXMeshLoader::InspectFile(filepath, ignite::AssetManager::GetInstance());
    }
    else
    {
        std::lock_guard<std::mutex> lock(s_InspectMutex);
        insp = ignite::MeshLoader::InspectFile(filepath, ignite::AssetManager::GetInstance());
    }

    Json animArr = Json::array();
    for (const auto &a : insp.animations)
    {
        animArr.push_back({ { "name", a.name }, { "duration", a.durationSeconds }, { "sampleRate", a.sampleRate }, { "channels", a.channelCount } });
    }
    Json matArr = Json::array();
    for (const auto &m : insp.materialNames)
        matArr.push_back(m);

    return Json({
        { "valid", insp.valid },
        { "error", insp.errorMessage },
        { "sourceFormat", insp.sourceFormat },
        { "isSkinned", insp.isSkinned },
        { "hasSkeleton", insp.hasSkeleton },
        { "nodeCount", insp.nodeCount },
        { "meshCount", insp.meshCount },
        { "submeshCount", insp.submeshCount },
        { "materialCount", insp.materialCount },
        { "textureCount", insp.textureCount },
        { "boneCount", insp.boneCount },
        { "materials", matArr },
        { "animations", animArr }
    }).dump();
}

IGN_API const char *Ignite_Importer_InspectFile(const char *filepath)
{
    s_JsonResultBuffer = InspectMeshFileInternal(filepath);
    return s_JsonResultBuffer.c_str();
}

IGN_API char *Ignite_Importer_InspectFileOwned(const char *filepath)
{
    const std::string json = InspectMeshFileInternal(filepath);
    char *out = static_cast<char *>(std::malloc(json.size() + 1));
    if (!out)
        return nullptr;
    std::memcpy(out, json.data(), json.size());
    out[json.size()] = '\0';
    return out;
}

IGN_API void Ignite_FreeString(char *ptr)
{
    std::free(ptr);
}

IGN_API bool Ignite_Importer_ImportMesh(const char *sourcePath, const char *destDir, const char *optionsJson)
{
    Ref<ignite::Project> project = ignite::Project::GetActive();
    auto *am = ignite::AssetManager::GetInstance();
    if (!project || !am || !sourcePath || !*sourcePath)
        return false;

    const std::filesystem::path src(sourcePath);
    std::error_code srcEc;
    if (!std::filesystem::exists(src, srcEc) || !std::filesystem::is_regular_file(src, srcEc))
    {
        SetLastError("Source mesh file does not exist.");
        return false;
    }
    const std::string srcExt = src.extension().string();
    const ignite::AssetType srcType = ignite::GetAssetTypeFromExtension(srcExt);
    if (!ignite::IsRawMeshSourceExtension(srcExt) && srcType != ignite::AssetType::StaticMesh && srcType != ignite::AssetType::SkeletalMesh)
    {
        SetLastError("Unsupported mesh source file extension.");
        return false;
    }

    const std::filesystem::path dstDir = (destDir && *destDir) ? std::filesystem::path(destDir) : project->GetAssetDirectory();
    if (!ignite::validation::IsPathContainedIn(dstDir, project->GetDirectory()))
    {
        SetLastError("Mesh import destination must be inside the active project directory.");
        return false;
    }
    std::filesystem::create_directories(dstDir);

    ignite::MeshImportOptions opts{};
    bool asSkeletal = false;
    bool trackSourceAsset = false;
    bool importMesh = true;
    bool importSkeleton = true;
    bool importAnimations = true;
    bool useExistingSkeletonForAnimations = false;
    uint64_t existingSkeletonHandle = 0;
    if (optionsJson && *optionsJson)
    {
        try
        {
            auto j = Json::parse(optionsJson);
            if (j.contains("asSkeletal")) asSkeletal = j["asSkeletal"].get<bool>();
            if (j.contains("trackSourceAsset")) trackSourceAsset = j["trackSourceAsset"].get<bool>();
            if (j.contains("importMesh")) importMesh = j["importMesh"].get<bool>();
            if (j.contains("importSkeleton")) importSkeleton = j["importSkeleton"].get<bool>();
            if (j.contains("importAnimations")) importAnimations = j["importAnimations"].get<bool>();
            if (j.contains("useExistingSkeletonForAnimations")) useExistingSkeletonForAnimations = j["useExistingSkeletonForAnimations"].get<bool>();
            if (j.contains("existingSkeletonHandle")) existingSkeletonHandle = j["existingSkeletonHandle"].get<uint64_t>();
            if (j.contains("importScale")) opts.importScale = j["importScale"].get<float>();
            if (j.contains("convertSceneUnits")) opts.convertSceneUnits = j["convertSceneUnits"].get<bool>();
            if (j.contains("flipUVs")) opts.flipUVs = j["flipUVs"].get<bool>();
            if (j.contains("computeNormalsIfMissing")) opts.computeNormalsIfMissing = j["computeNormalsIfMissing"].get<bool>();
            if (j.contains("computeTangents")) opts.computeTangents = j["computeTangents"].get<bool>();
            if (j.contains("combineMeshes")) opts.combineMeshes = j["combineMeshes"].get<bool>();
            if (j.contains("generatePrefab")) opts.generatePrefab = j["generatePrefab"].get<bool>();
            if (j.contains("importMaterials")) opts.importMaterials = j["importMaterials"].get<bool>();
            if (j.contains("importTextures")) opts.importTextures = j["importTextures"].get<bool>();
            if (j.contains("bakeNodeTransforms")) opts.bakeNodeTransforms = j["bakeNodeTransforms"].get<bool>();
            if (j.contains("optimizeMesh")) opts.optimizeMesh = j["optimizeMesh"].get<bool>();
            if (j.contains("generateLODs")) opts.generateLODs = j["generateLODs"].get<bool>();
            if (j.contains("lodCount")) opts.lodCount = std::clamp(j["lodCount"].get<uint32_t>(), 1u, 8u);
        }
        catch (...) {}
    }

    ignite::AssetMetaData sourceMeta;
    sourceMeta.filepath = src;
    if (asSkeletal)
    {
        sourceMeta.type = ignite::AssetType::SkeletalMesh;
        ignite::SkeletalMeshImportPayload payload;
        payload.targetDirectory = dstDir;
        payload.meshOptions = opts;
        payload.importMaterials = opts.importMaterials;
        payload.importTextures = opts.importTextures;
        payload.combineMeshes = opts.combineMeshes;
        payload.generatePrefab = opts.generatePrefab;
        payload.importMesh = importMesh;
        payload.importSkeleton = importSkeleton;
        payload.importAnimations = importAnimations;
        payload.useExistingSkeletonForAnimations = useExistingSkeletonForAnimations;
        payload.existingSkeletonHandle = ignite::AssetHandle(existingSkeletonHandle);
        payload.overwriteExisting = false;
        payload.trackSourceAsset = trackSourceAsset;
        return ignite::AssetImporter::ImportSkeletalMesh(ignite::AssetHandle(), sourceMeta, am, payload) != nullptr;
    }
    else
    {
        sourceMeta.type = ignite::AssetType::StaticMesh;
        ignite::StaticMeshImportPayload payload;
        payload.targetDirectory = dstDir;
        payload.meshOptions = opts;
        payload.importMaterials = opts.importMaterials;
        payload.importTextures = opts.importTextures;
        payload.combineMeshes = opts.combineMeshes;
        payload.generatePrefab = opts.generatePrefab;
        payload.overwriteExisting = false;
        payload.trackSourceAsset = trackSourceAsset;
        return ignite::AssetImporter::ImportStaticMesh(ignite::AssetHandle(), sourceMeta, am, payload) != nullptr;
    }
}

static std::shared_ptr<ignite::BatchImportSession> GetOrCreateBatchImportSession(uint64_t sessionId)
{
    if (sessionId == 0)
        return nullptr;

    static std::mutex s_BatchSessionsMutex;
    static std::unordered_map<uint64_t, std::shared_ptr<ignite::BatchImportSession>> s_BatchSessions;
    static std::deque<uint64_t> s_BatchSessionOrder;
    constexpr size_t kMaxBatchSessions = 32;

    std::lock_guard<std::mutex> lock(s_BatchSessionsMutex);
    auto it = s_BatchSessions.find(sessionId);
    if (it != s_BatchSessions.end())
    {
        return it->second;
    }

    while (s_BatchSessionOrder.size() >= kMaxBatchSessions)
    {
        const uint64_t oldestId = s_BatchSessionOrder.front();
        s_BatchSessionOrder.pop_front();
        s_BatchSessions.erase(oldestId);
    }

    auto session = std::make_shared<ignite::BatchImportSession>();
    s_BatchSessions[sessionId] = session;
    s_BatchSessionOrder.push_back(sessionId);
    return session;
}

IGN_API bool Ignite_Importer_ImportMeshAsync(const char *sourcePath, const char *destDir, const char *optionsJson)
{
    ClearLastError();
    Ref<ignite::Project> project = ignite::Project::GetActive();
    auto *am = ignite::AssetManager::GetInstance();
    if (!project || !am || !sourcePath || !*sourcePath)
    {
        SetLastError("No active project or empty source mesh path.");
        return false;
    }

    const std::filesystem::path src(sourcePath);
    std::error_code ec;
    if (!std::filesystem::exists(src, ec) || !std::filesystem::is_regular_file(src, ec))
    {
        SetLastError("Source mesh file does not exist.");
        return false;
    }
    const std::string srcExt = src.extension().string();
    const ignite::AssetType srcType = ignite::GetAssetTypeFromExtension(srcExt);
    if (!ignite::IsRawMeshSourceExtension(srcExt) && srcType != ignite::AssetType::StaticMesh && srcType != ignite::AssetType::SkeletalMesh)
    {
        SetLastError("Unsupported mesh source file extension.");
        return false;
    }

    const std::filesystem::path dstDir = (destDir && *destDir) ? std::filesystem::path(destDir) : project->GetAssetDirectory();
    if (!ignite::validation::IsPathContainedIn(dstDir, project->GetDirectory()))
    {
        SetLastError("Mesh import destination must be inside the active project directory.");
        return false;
    }
    std::filesystem::create_directories(dstDir, ec);

    ignite::MeshImportOptions opts{};
    bool asSkeletal = false;
    bool trackSourceAsset = false;
    bool importMesh = true;
    bool importSkeleton = true;
    bool importAnimations = true;
    bool useExistingSkeletonForAnimations = false;
    bool forceRebuild = false;
    uint64_t existingSkeletonHandle = 0;
    uint64_t batchSessionId = 0;
    ignite::ImportCollisionPolicy batchMaterialCollision = ignite::ImportCollisionPolicy::ReuseExisting;
    ignite::ImportCollisionPolicy existingMaterialCollision = ignite::ImportCollisionPolicy::CreateSeparate;
    if (optionsJson && *optionsJson)
    {
        try
        {
            auto j = Json::parse(optionsJson);
            if (j.contains("asSkeletal")) asSkeletal = j["asSkeletal"].get<bool>();
            if (j.contains("trackSourceAsset")) trackSourceAsset = j["trackSourceAsset"].get<bool>();
            if (j.contains("importMesh")) importMesh = j["importMesh"].get<bool>();
            if (j.contains("importSkeleton")) importSkeleton = j["importSkeleton"].get<bool>();
            if (j.contains("importAnimations")) importAnimations = j["importAnimations"].get<bool>();
            if (j.contains("useExistingSkeletonForAnimations")) useExistingSkeletonForAnimations = j["useExistingSkeletonForAnimations"].get<bool>();
            if (j.contains("existingSkeletonHandle")) existingSkeletonHandle = j["existingSkeletonHandle"].get<uint64_t>();
            if (j.contains("forceRebuild")) forceRebuild = j["forceRebuild"].get<bool>();
            if (j.contains("batchSessionId")) batchSessionId = j["batchSessionId"].get<uint64_t>();
            if (j.contains("batchMaterialCollision") && j["batchMaterialCollision"].is_string())
            {
                const std::string p = j["batchMaterialCollision"].get<std::string>();
                batchMaterialCollision = (p == "separate")
                    ? ignite::ImportCollisionPolicy::CreateSeparate
                    : ignite::ImportCollisionPolicy::ReuseExisting;
            }
            if (j.contains("existingMaterialCollision") && j["existingMaterialCollision"].is_string())
            {
                const std::string p = j["existingMaterialCollision"].get<std::string>();
                existingMaterialCollision = (p == "reuse")
                    ? ignite::ImportCollisionPolicy::ReuseExisting
                    : ignite::ImportCollisionPolicy::CreateSeparate;
            }
            if (j.contains("importScale")) opts.importScale = j["importScale"].get<float>();
            if (j.contains("importTranslation") && j["importTranslation"].is_array() && j["importTranslation"].size() >= 3)
            {
                opts.importTranslation = {
                    j["importTranslation"][0].get<float>(),
                    j["importTranslation"][1].get<float>(),
                    j["importTranslation"][2].get<float>()
                };
            }
            if (j.contains("importRotationDegrees") && j["importRotationDegrees"].is_array() && j["importRotationDegrees"].size() >= 3)
            {
                opts.importRotationDegrees = {
                    j["importRotationDegrees"][0].get<float>(),
                    j["importRotationDegrees"][1].get<float>(),
                    j["importRotationDegrees"][2].get<float>()
                };
            }
            if (j.contains("convertSceneUnits")) opts.convertSceneUnits = j["convertSceneUnits"].get<bool>();
            if (j.contains("flipUVs")) opts.flipUVs = j["flipUVs"].get<bool>();
            if (j.contains("importVertexColors")) opts.importVertexColors = j["importVertexColors"].get<bool>();
            if (j.contains("computeNormalsIfMissing")) opts.computeNormalsIfMissing = j["computeNormalsIfMissing"].get<bool>();
            if (j.contains("computeTangents")) opts.computeTangents = j["computeTangents"].get<bool>();
            if (j.contains("combineMeshes")) opts.combineMeshes = j["combineMeshes"].get<bool>();
            if (j.contains("generatePrefab")) opts.generatePrefab = j["generatePrefab"].get<bool>();
            if (j.contains("importMaterials")) opts.importMaterials = j["importMaterials"].get<bool>();
            if (j.contains("importTextures")) opts.importTextures = j["importTextures"].get<bool>();
            if (j.contains("bakeNodeTransforms")) opts.bakeNodeTransforms = j["bakeNodeTransforms"].get<bool>();
            if (j.contains("optimizeMesh")) opts.optimizeMesh = j["optimizeMesh"].get<bool>();
            if (j.contains("generateLODs")) opts.generateLODs = j["generateLODs"].get<bool>();
            if (j.contains("lodCount")) opts.lodCount = std::clamp(j["lodCount"].get<uint32_t>(), 1u, 8u);
            if (j.contains("animationSampleRate")) opts.animationSampleRate = std::clamp(j["animationSampleRate"].get<float>(), 1.0f, 240.0f);
            if (j.contains("importAllAnimations")) opts.importAllAnimations = j["importAllAnimations"].get<bool>();
            if (j.contains("selectedAnimationIndices") && j["selectedAnimationIndices"].is_array())
            {
                opts.selectedAnimationIndices.clear();
                for (const auto &v : j["selectedAnimationIndices"])
                    opts.selectedAnimationIndices.push_back(v.get<int>());
            }
        }
        catch (...) {}
    }

    std::shared_ptr<ignite::BatchImportSession> batchSession = GetOrCreateBatchImportSession(batchSessionId);
    const std::string jobLabel = std::string("Importing ") + src.filename().string() + "...";
    ignite::AssetWorker::SubmitJob(jobLabel, [project, src, dstDir, opts, asSkeletal, trackSourceAsset, importMesh, importSkeleton, importAnimations, useExistingSkeletonForAnimations, forceRebuild, existingSkeletonHandle, batchSession, batchMaterialCollision, existingMaterialCollision, jobLabel]()
    {
        auto *workerAm = ignite::AssetManager::GetInstance();
        if (!workerAm || ignite::Project::GetActive() != project)
            return;

        ignite::AssetWorker::ReportStatus(jobLabel, 0.35f);
        ignite::AssetMetaData sourceMeta;
        sourceMeta.filepath = src;
        bool ok = false;
        if (asSkeletal)
        {
            sourceMeta.type = ignite::AssetType::SkeletalMesh;
            ignite::SkeletalMeshImportPayload payload;
            payload.targetDirectory = dstDir;
            payload.meshOptions = opts;
            payload.importMaterials = opts.importMaterials;
            payload.importTextures = opts.importTextures;
            payload.combineMeshes = opts.combineMeshes;
            payload.generatePrefab = opts.generatePrefab;
            payload.importMesh = importMesh;
            payload.importSkeleton = importSkeleton;
            payload.importAnimations = importAnimations;
            payload.useExistingSkeletonForAnimations = useExistingSkeletonForAnimations;
            payload.existingSkeletonHandle = ignite::AssetHandle(existingSkeletonHandle);
            payload.forceRebuild = forceRebuild;
            payload.overwriteExisting = false;
            payload.trackSourceAsset = trackSourceAsset;
            payload.batchSession = batchSession;
            payload.batchMaterialCollision = batchMaterialCollision;
            payload.existingMaterialCollision = existingMaterialCollision;
            ok = ignite::AssetImporter::ImportSkeletalMesh(ignite::AssetHandle(), sourceMeta, workerAm, payload) != nullptr || !importMesh;
        }
        else
        {
            sourceMeta.type = ignite::AssetType::StaticMesh;
            ignite::StaticMeshImportPayload payload;
            payload.targetDirectory = dstDir;
            payload.meshOptions = opts;
            payload.importMaterials = opts.importMaterials;
            payload.importTextures = opts.importTextures;
            payload.combineMeshes = opts.combineMeshes;
            payload.generatePrefab = opts.generatePrefab;
            payload.forceRebuild = forceRebuild;
            payload.overwriteExisting = false;
            payload.trackSourceAsset = trackSourceAsset;
            payload.batchSession = batchSession;
            payload.batchMaterialCollision = batchMaterialCollision;
            payload.existingMaterialCollision = existingMaterialCollision;
            ok = ignite::AssetImporter::ImportStaticMesh(ignite::AssetHandle(), sourceMeta, workerAm, payload) != nullptr;
        }

        ignite::Application::SubmitToMainThread([project, ok]()
        {
            if (ok && ignite::Project::GetActive() == project)
            {
                project->ValidateAssetRegistry();
                project->SerializeAssetRegistry();
                ignite::EditorHostLayer::BumpSceneRevision();
            }
            ignite::AssetWorker::ReportStatus("Ready", 1.0f);
        });
    });
    return true;
}

IGN_API bool Ignite_Importer_ImportTextureAsync(const char *sourcePath, const char *destDir)
{
    ClearLastError();
    Ref<ignite::Project> project = ignite::Project::GetActive();
    auto *am = ignite::AssetManager::GetInstance();
    if (!project || !am || !sourcePath || !*sourcePath)
    {
        SetLastError("No active project or empty source texture path.");
        return false;
    }

    const std::filesystem::path src(sourcePath);
    std::error_code ec;
    if (!std::filesystem::exists(src, ec) || !std::filesystem::is_regular_file(src, ec))
    {
        SetLastError("Source texture file does not exist.");
        return false;
    }

    std::string extLower = src.extension().string();
    std::transform(extLower.begin(), extLower.end(), extLower.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    if (extLower != ".png" && extLower != ".jpg" && extLower != ".jpeg" && extLower != ".hdr" && extLower != ".exr" && extLower != ".tga" && extLower != ".dds")
    {
        SetLastError("Unsupported texture extension.");
        return false;
    }

    const std::filesystem::path dstDir = (destDir && *destDir) ? std::filesystem::path(destDir) : project->GetAssetDirectory();
    if (!ignite::validation::IsPathContainedIn(dstDir, project->GetDirectory()))
    {
        SetLastError("Texture import destination must be inside the active project directory.");
        return false;
    }
    std::filesystem::create_directories(dstDir, ec);

    const std::string jobLabel = std::string("Importing ") + src.filename().string() + "...";
    ignite::AssetWorker::SubmitJob(jobLabel, [project, src, dstDir, extLower, jobLabel]()
    {
        auto *workerAm = ignite::AssetManager::GetInstance();
        if (!workerAm || ignite::Project::GetActive() != project)
            return;

        ignite::AssetWorker::ReportStatus(jobLabel, 0.25f);
        std::error_code copyEc;
        std::filesystem::create_directories(dstDir, copyEc);
        const std::string stem = ignite::AssetImporter::SanitizeAssetName(src.stem().string(), "Texture");
        const std::filesystem::path dstPath = ignite::AssetImporter::BuildUniqueAssetPath(
            dstDir, stem, extLower, workerAm, nullptr, true);

        const bool ok = std::filesystem::copy_file(src, dstPath, std::filesystem::copy_options::overwrite_existing, copyEc) && !copyEc;
        if (!ok)
        {
            ignite::Logger::GetLogger()->error("[Asset Importer] Failed to copy texture '{}' -> '{}': {}", src.string(), dstPath.string(), copyEc.message());
        }
        ignite::AssetWorker::ReportStatus(jobLabel, 0.85f);

        ignite::Application::SubmitToMainThread([project, ok]()
        {
            if (ok && ignite::Project::GetActive() == project)
            {
                project->ValidateAssetRegistry();
                project->SerializeAssetRegistry();
                ignite::EditorHostLayer::BumpSceneRevision();
            }
            ignite::AssetWorker::ReportStatus("Ready", 1.0f);
        });
    });
    return true;
}

IGN_API bool Ignite_Importer_ImportAssetAsync(const char *sourcePath, const char *destDir)
{
    ClearLastError();
    Ref<ignite::Project> project = ignite::Project::GetActive();
    auto *am = ignite::AssetManager::GetInstance();
    if (!project || !am || !sourcePath || !*sourcePath)
    {
        SetLastError("No active project or empty source asset path.");
        return false;
    }

    const std::filesystem::path src(sourcePath);
    std::error_code ec;
    if (!std::filesystem::exists(src, ec) || !std::filesystem::is_regular_file(src, ec))
    {
        SetLastError("Source asset file does not exist.");
        return false;
    }

    std::string extLower = src.extension().string();
    std::transform(extLower.begin(), extLower.end(), extLower.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    const ignite::AssetType assetType = ignite::GetAssetTypeFromExtension(extLower);
    if (assetType == ignite::AssetType::Invalid ||
        assetType == ignite::AssetType::Metadata ||
        assetType == ignite::AssetType::Project)
    {
        SetLastError("Unsupported asset file extension.");
        return false;
    }

    const std::filesystem::path dstDir = (destDir && *destDir) ? std::filesystem::path(destDir) : project->GetAssetDirectory();
    if (!ignite::validation::IsPathContainedIn(dstDir, project->GetDirectory()))
    {
        SetLastError("Asset import destination must be inside the active project directory.");
        return false;
    }
    std::filesystem::create_directories(dstDir, ec);

    const std::string jobLabel = std::string("Importing ") + src.filename().string() + "...";
    ignite::AssetWorker::SubmitJob(jobLabel, [project, src, dstDir, extLower, assetType, jobLabel]()
    {
        static std::mutex s_ImportCopyMutex;
        auto *workerAm = ignite::AssetManager::GetInstance();
        if (!workerAm || ignite::Project::GetActive() != project)
            return;

        ignite::AssetWorker::ReportStatus(jobLabel, 0.25f);
        std::filesystem::path dstPath;
        bool ok = false;
        {
            std::lock_guard<std::mutex> lock(s_ImportCopyMutex);
            std::error_code copyEc;
            const std::filesystem::path canonSrc = std::filesystem::weakly_canonical(src, copyEc);
            const std::filesystem::path canonAssetDir = std::filesystem::weakly_canonical(project->GetAssetDirectory(), copyEc);
            const bool insideAssets = !copyEc && ignite::validation::IsPathContainedIn(canonSrc, canonAssetDir);
            const bool alreadyRegistered = insideAssets && (workerAm->GetAssetHandle(project->GetProjectRelativeFilepath(canonSrc)) != ignite::AssetHandle(0));

            if (insideAssets && !alreadyRegistered)
            {
                dstPath = canonSrc;
                ok = true;
            }
            else
            {
                copyEc.clear();
                std::filesystem::create_directories(dstDir, copyEc);
                const std::string stem = ignite::AssetImporter::SanitizeAssetName(src.stem().string(), "Asset");
                dstPath = ignite::AssetImporter::BuildUniqueAssetPath(dstDir, stem, extLower, workerAm, nullptr, true);
                ok = std::filesystem::copy_file(src, dstPath, std::filesystem::copy_options::overwrite_existing, copyEc) && !copyEc;
                if (!ok)
                {
                    ignite::Logger::GetLogger()->error("[Asset Importer] Failed to copy asset '{}' -> '{}': {}", src.string(), dstPath.string(), copyEc.message());
                }
            }
        }
        ignite::AssetWorker::ReportStatus(jobLabel, 0.85f);

        ignite::Application::SubmitToMainThread([project, dstPath, assetType, ok]()
        {
            if (ok && ignite::Project::GetActive() == project)
            {
                auto *mainAm = ignite::AssetManager::GetInstance();
                if (mainAm)
                {
                    const std::filesystem::path relPath = project->GetProjectRelativeFilepath(dstPath);
                    if (mainAm->GetAssetHandle(relPath) == ignite::AssetHandle(0))
                    {
                        ignite::AssetMetaData md;
                        md.filepath = relPath;
                        md.type = assetType;
                        mainAm->AssignMetaData(ignite::AssetHandle(), md);
                    }
                }
                project->ValidateAssetRegistry();
                project->SerializeAssetRegistry();
                ignite::EditorHostLayer::BumpSceneRevision();
            }
            ignite::AssetWorker::ReportStatus("Ready", 1.0f);
        });
    });
    return true;
}

// ======================================
// M7 Generic Component JSON Inspector
// ======================================

IGN_API bool Ignite_Entity_HasComponent(uint64_t uuid, int componentType)
{
    Ref<ignite::Scene> scene = helper::GetActiveScene();
    if (!scene || uuid == 0)
        return false;
    ignite::Entity e = ignite::SceneManager::GetEntity(scene.get(), ignite::UUID(uuid));
    if (!e.IsValid())
        return false;

    switch (componentType)
    {
    case ignite::CompType_ID: return e.HasComponent<ignite::IDComponent>();
    case ignite::CompType_Transform: return e.HasComponent<ignite::TransformComponent>();
    case ignite::CompType_Rendering: return e.HasComponent<ignite::RenderingComponent>();
    case ignite::CompType_Arrow: return e.HasComponent<ignite::ArrowComponent>();
    case ignite::CompType_Camera: return e.HasComponent<ignite::CameraComponent>();
    case ignite::CompType_Widget: return e.HasComponent<ignite::WidgetComponent>();
    case ignite::CompType_Sprite2D: return e.HasComponent<ignite::Sprite2DComponent>();
    case ignite::CompType_Circle2D: return e.HasComponent<ignite::Circle2DComponent>();
    case ignite::CompType_PointLight2D: return e.HasComponent<ignite::PointLight2DComponent>();
    case ignite::CompType_Text: return e.HasComponent<ignite::TextComponent>();
    case ignite::CompType_SkeletalMesh: return e.HasComponent<ignite::SkeletalMeshComponent>();
    case ignite::CompType_StaticMesh: return e.HasComponent<ignite::StaticMeshComponent>();
    case ignite::CompType_DirectionalLight: return e.HasComponent<ignite::DirectionalLightComponent>();
    case ignite::CompType_PointLight: return e.HasComponent<ignite::PointLightComponent>();
    case ignite::CompType_SpotLight: return e.HasComponent<ignite::SpotLightComponent>();
    case ignite::CompType_IrradianceVolume: return e.HasComponent<ignite::IrradianceVolumeComponent>();
    case ignite::CompType_ReflectionProbe: return e.HasComponent<ignite::ReflectionProbeComponent>();
    case ignite::CompType_WorldEnvironment: return e.HasComponent<ignite::WorldEnvironment>();
    case ignite::CompType_BoxCollider2D: return e.HasComponent<ignite::BoxCollider2DComponent>();
    case ignite::CompType_CircleCollider2D: return e.HasComponent<ignite::CircleCollider2DComponent>();
    case ignite::CompType_Rigidbody2D: return e.HasComponent<ignite::Rigidbody2DComponent>();
    case ignite::CompType_Rigidbody: return e.HasComponent<ignite::RigidbodyComponent>();
    case ignite::CompType_PlaneCollider: return e.HasComponent<ignite::PlaneColliderComponent>();
    case ignite::CompType_BoxCollider: return e.HasComponent<ignite::BoxColliderComponent>();
    case ignite::CompType_SphereCollider: return e.HasComponent<ignite::SphereColliderComponent>();
    case ignite::CompType_CapsuleCollider: return e.HasComponent<ignite::CapsuleColliderComponent>();
    case ignite::CompType_MeshCollider: return e.HasComponent<ignite::MeshColliderComponent>();
    case ignite::CompType_HeightFieldCollider: return e.HasComponent<ignite::HeightFieldColliderComponent>();
    case ignite::CompType_CharacterController: return e.HasComponent<ignite::CharacterControllerComponent>();
    case ignite::CompType_PhysicsJoint: return e.HasComponent<ignite::PhysicsJointComponent>();
    case ignite::CompType_Vehicle: return e.HasComponent<ignite::VehicleComponent>();
    case ignite::CompType_Ragdoll: return e.HasComponent<ignite::RagdollComponent>();
    case ignite::CompType_AudioSource: return e.HasComponent<ignite::AudioSourceComponent>();
    case ignite::CompType_AudioListener: return e.HasComponent<ignite::AudioListenerComponent>();
    case ignite::CompType_Script: return e.HasComponent<ignite::ScriptComponent>();
    case ignite::CompType_LuaScript: return e.HasComponent<ignite::LuaScriptComponent>();
    case ignite::CompType_Animator2D: return e.HasComponent<ignite::Animator2DComponent>();
    case ignite::CompType_Terrain: return e.HasComponent<ignite::TerrainComponent>();
    case ignite::CompType_Prefab: return e.HasComponent<ignite::PrefabComponent>();
    case ignite::CompType_ParticleSystem: return e.HasComponent<ignite::ParticleSystemComponent>();
    case ignite::CompType_NetworkIdentity: return e.HasComponent<ignite::NetworkIdentityComponent>();
    case ignite::CompType_NavMesh: return e.HasComponent<ignite::NavMeshComponent>();
    case ignite::CompType_NavAgent: return e.HasComponent<ignite::NavAgentComponent>();
    case ignite::CompType_BehaviorTree: return e.HasComponent<ignite::BehaviorTreeComponent>();
    case ignite::CompType_Decal: return e.HasComponent<ignite::DecalComponent>();
    case ignite::CompType_VirtualCamera: return e.HasComponent<ignite::VirtualCameraComponent>();
    case ignite::CompType_SpringArm: return e.HasComponent<ignite::SpringArmComponent>();
    case ignite::CompType_TimeDilation: return e.HasComponent<ignite::TimeDilationComponent>();
    case ignite::CompType_GameplayTag: return e.HasComponent<ignite::GameplayTagComponent>();
    case ignite::CompType_VfxEffect: return e.HasComponent<ignite::VfxEffectComponent>();
    case ignite::CompType_TrailRenderer: return e.HasComponent<ignite::TrailRendererComponent>();
    case ignite::CompType_AudioReverbZone: return e.HasComponent<ignite::AudioReverbZoneComponent>();
    case ignite::CompType_SaveableEntity: return e.HasComponent<ignite::SaveableEntityComponent>();
    case ignite::CompType_StreamingVolume: return e.HasComponent<ignite::StreamingVolumeComponent>();
    default: return false;
    }
}

IGN_API const char *Ignite_Component_GetJson(uint64_t uuid, int componentType)
{
    s_JsonResultBuffer = "{}";
    Ref<ignite::Scene> scene = helper::GetActiveScene();
    if (!scene || uuid == 0)
        return s_JsonResultBuffer.c_str();
    ignite::Entity e = ignite::SceneManager::GetEntity(scene.get(), ignite::UUID(uuid));
    if (!e.IsValid())
        return s_JsonResultBuffer.c_str();

    Json j = Json::object();
    switch (componentType)
    {
    case ignite::CompType_Rendering:
        if (e.HasComponent<ignite::RenderingComponent>())
        {
            const auto &c = e.GetComponent<ignite::RenderingComponent>();
            j = { { "visible", c.visible }, { "mobility", static_cast<int>(c.mobility) }, { "castShadow", c.castShadow }, { "receiveShadow", c.receiveShadow }, { "contributeGI", c.contributeGI }, { "receiveGI", c.receiveGI } };
        }
        break;
    case ignite::CompType_Arrow:
        if (e.HasComponent<ignite::ArrowComponent>())
        {
            const auto &c = e.GetComponent<ignite::ArrowComponent>();
            j = {
                { "color", Vec4Json(c.color) },
                { "length", c.length },
                { "headSize", c.headSize },
                { "editorOnly", c.editorOnly }
            };
        }
        break;
    case ignite::CompType_Widget:
        if (e.HasComponent<ignite::WidgetComponent>())
        {
            j = { { "widgetHandle", static_cast<uint64_t>(e.GetComponent<ignite::WidgetComponent>().widgetHandle) } };
        }
        break;
    case ignite::CompType_Camera:
        if (e.HasComponent<ignite::CameraComponent>())
        {
            const auto &c = e.GetComponent<ignite::CameraComponent>();
            const auto &lens = c.camera.lens;
            const auto &pp = c.camera.postProcessing;
            const auto &cg = pp.colorGrading;
            const auto &ae = pp.autoExposure;
            j = {
                { "primary", c.primary },
                { "projectionType", static_cast<int>(c.camera.projectionType) },
                { "fov", c.camera.fov },
                { "nearPlane", c.camera.nearPlane },
                { "farPlane", c.camera.farPlane },
                { "orthoSize", c.camera.orthoSize },
                { "aspectPreset", static_cast<int>(c.camera.GetAspectRatioPreset()) },
                { "lens", {
                    { "enabledDOF", lens.enabledDOF },
                    { "focalLength", lens.focalLength },
                    { "focalDistance", lens.focalDistance },
                    { "fStop", lens.fStop },
                    { "focusRange", lens.focusRange },
                    { "blurAmount", lens.blurAmount }
                } },
                { "postProcessing", {
                    { "enableVignette", pp.enableVignette },
                    { "enableChromAb", pp.enableChromAb },
                    { "enableBloom", pp.enableBloom },
                    { "enableSSAO", pp.enableSSAO },
                    { "debugSSAO", pp.debugSSAO },
                    { "bloomIntensity", pp.bloomIntensity },
                    { "bloomThreshold", pp.bloomThreshold },
                    { "bloomKnee", pp.bloomKnee },
                    { "bloomRadius", pp.bloomRadius },
                    { "bloomIterations", pp.bloomIterations },
                    { "vignetteRadius", pp.vignetteRadius },
                    { "vignetteSoftness", pp.vignetteSoftness },
                    { "vignetteIntensity", pp.vignetteIntensity },
                    { "vignetteColor", Vec3Json(pp.vignetteColor) },
                    { "chromAbAmount", pp.chromAbAmount },
                    { "chromAbRadial", pp.chromAbRadial },
                    { "aoMode", static_cast<int>(pp.aoMode) },
                    { "aoRadius", pp.aoRadius },
                    { "aoBias", pp.aoBias },
                    { "aoIntensity", pp.aoIntensity },
                    { "aoPower", pp.aoPower },
                    { "sampleMethod", static_cast<int>(pp.sampleMethod) },
                    { "taaProperties", { { "blendFactor", pp.taaProperties.blendFactor } } },
                    { "msaaProperties", { { "sampleCount", pp.msaaProperties.sampleCount } } },
                    { "fxaaProperties", {
                        { "subpixQuality", pp.fxaaProperties.subpixQuality },
                        { "edgeThreshold", pp.fxaaProperties.edgeThreshold },
                        { "edgeThresholdMin", pp.fxaaProperties.edgeThresholdMin }
                    } },
                    { "renderScale", pp.renderScale },
                    { "upscalingMode", static_cast<int>(pp.upscalingMode) },
                    { "upscaleSharpness", pp.upscaleSharpness },
                    { "tonemapMode", static_cast<int>(pp.tonemapMode) },
                    { "colorGrading", {
                        { "enabled", cg.enabled },
                        { "exposure", cg.exposure },
                        { "gamma", cg.gamma },
                        { "temperature", cg.temperature },
                        { "tint", cg.tint },
                        { "contrast", cg.contrast },
                        { "saturation", cg.saturation },
                        { "vibrance", cg.vibrance },
                        { "lift", Vec3Json(cg.lift) },
                        { "gammaColor", Vec3Json(cg.gammaColor) },
                        { "gain", Vec3Json(cg.gain) },
                        { "lutTextureHandle", cg.lutTextureHandle },
                        { "lutIntensity", cg.lutIntensity }
                    } },
                    { "autoExposure", {
                        { "enabled", ae.enabled },
                        { "minEV", ae.minEV },
                        { "maxEV", ae.maxEV },
                        { "adaptSpeedUp", ae.adaptSpeedUp },
                        { "adaptSpeedDown", ae.adaptSpeedDown },
                        { "exposureCompensation", ae.exposureCompensation }
                    } }
                } }
            };
        }
        break;
    case ignite::CompType_Sprite2D:
        if (e.HasComponent<ignite::Sprite2DComponent>())
        {
            const auto &c = e.GetComponent<ignite::Sprite2DComponent>();
            j = { { "handle", static_cast<uint64_t>(c.handle) }, { "materialHandle", static_cast<uint64_t>(c.materialHandle) }, { "color", Vec4Json(c.color) }, { "tilingFactor", Vec2Json(c.tilingFactor) }, { "flipX", c.flipX }, { "flipY", c.flipY } };
        }
        break;
    case ignite::CompType_Circle2D:
        if (e.HasComponent<ignite::Circle2DComponent>())
        {
            const auto &c = e.GetComponent<ignite::Circle2DComponent>();
            j = { { "color", Vec4Json(c.color) }, { "thickness", c.thickness }, { "fade", c.fade } };
        }
        break;
    case ignite::CompType_PointLight2D:
        if (e.HasComponent<ignite::PointLight2DComponent>())
        {
            const auto &c = e.GetComponent<ignite::PointLight2DComponent>();
            j = { { "color", Vec4Json(c.color) }, { "radius", c.radius }, { "intensity", c.intensity }, { "enabled", c.enabled } };
        }
        break;
    case ignite::CompType_Text:
        if (e.HasComponent<ignite::TextComponent>())
        {
            const auto &c = e.GetComponent<ignite::TextComponent>();
            j = { { "fontHandle", static_cast<uint64_t>(c.fontHandle) }, { "text", c.text }, { "color", Vec4Json(c.color) }, { "kerning", c.kerning }, { "lineSpacing", c.lineSpacing }, { "fontSize", c.fontSize }, { "screenSpace", c.screenSpace }, { "billboard", c.billboard }, { "centerAlign", c.centerAlign } };
        }
        break;
    case ignite::CompType_StaticMesh:
        if (e.HasComponent<ignite::StaticMeshComponent>())
        {
            const auto &c = e.GetComponent<ignite::StaticMeshComponent>();
            Json ov = Json::array();
            for (auto h : c.materialOverrides) ov.push_back(static_cast<uint64_t>(h));
            j = { { "handle", static_cast<uint64_t>(c.handle) }, { "lodBias", c.lodBias }, { "materialOverrides", ov } };
        }
        break;
    case ignite::CompType_SkeletalMesh:
        if (e.HasComponent<ignite::SkeletalMeshComponent>())
        {
            const auto &c = e.GetComponent<ignite::SkeletalMeshComponent>();
            Json ov = Json::array();
            for (auto h : c.materialOverrides) ov.push_back(static_cast<uint64_t>(h));
            j = { { "handle", static_cast<uint64_t>(c.handle) }, { "animatorHandle", static_cast<uint64_t>(c.runtimeAnimatorHandle) }, { "uniqueAnimator", c.uniqueAnimator }, { "usePhysicsRootMotion", c.usePhysicsRootMotion }, { "materialOverrides", ov } };
        }
        break;
    case ignite::CompType_DirectionalLight:
        if (e.HasComponent<ignite::DirectionalLightComponent>())
        {
            const auto &c = e.GetComponent<ignite::DirectionalLightComponent>();
            j = { { "color", Vec4Json(c.color) }, { "intensity", c.intensity }, { "angularRadius", c.angularRadius }, { "shadowStrength", c.shadowStrength }, { "shadowMinBias", c.shadowMinBias }, { "shadowMaxBias", c.shadowMaxBias }, { "pcfRadius", c.pcfRadius }, { "shadowDistance", c.shadowDistance }, { "shadowResolution", c.shadowResolution }, { "cascadeShadow", c.cascadeShadow }, { "softShadows", c.softShadows }, { "bakeIndirect", c.bakeIndirect } };
        }
        break;
    case ignite::CompType_PointLight:
        if (e.HasComponent<ignite::PointLightComponent>())
        {
            const auto &c = e.GetComponent<ignite::PointLightComponent>();
            j = { { "color", Vec4Json(c.color) }, { "intensity", c.intensity }, { "range", c.range }, { "enabled", c.enabled }, { "bakeIndirect", c.bakeIndirect }, { "castShadow", c.castShadow }, { "softShadows", c.softShadows }, { "shadowStrength", c.shadowStrength }, { "shadowBias", c.shadowBias } };
        }
        break;
    case ignite::CompType_SpotLight:
        if (e.HasComponent<ignite::SpotLightComponent>())
        {
            const auto &c = e.GetComponent<ignite::SpotLightComponent>();
            j = { { "color", Vec4Json(c.color) }, { "intensity", c.intensity }, { "range", c.range }, { "innerConeAngle", c.innerConeAngle }, { "outerConeAngle", c.outerConeAngle }, { "enabled", c.enabled }, { "castShadow", c.castShadow }, { "softShadows", c.softShadows }, { "bakeIndirect", c.bakeIndirect } };
        }
        break;
    case ignite::CompType_IrradianceVolume:
        if (e.HasComponent<ignite::IrradianceVolumeComponent>())
        {
            const auto &c = e.GetComponent<ignite::IrradianceVolumeComponent>();
            j = {
                { "extents", Vec3Json(c.extents) }, { "spacing", c.spacing }, { "bounces", c.bounces },
                { "captureResolution", c.captureResolution }, { "runtimeMode", c.runtimeMode },
                { "skyVisibilitySplit", c.skyVisibilitySplit }, { "normalBias", c.normalBias },
                { "viewBias", c.viewBias }, { "edgeFade", c.edgeFade }, { "intensity", c.intensity },
                { "priority", c.priority }, { "dynamicRelight", c.dynamicRelight },
                { "relightProbesPerFrame", c.relightProbesPerFrame },
                { "relightHysteresis", c.relightHysteresis },
                { "bakedAssetPath", c.bakedAssetPath }
            };
        }
        break;
    case ignite::CompType_ReflectionProbe:
        if (e.HasComponent<ignite::ReflectionProbeComponent>())
        {
            const auto &c = e.GetComponent<ignite::ReflectionProbeComponent>();
            j = { { "influenceExtents", Vec3Json(c.influenceExtents) }, { "projectionExtents", Vec3Json(c.projectionExtents) }, { "captureOffset", Vec3Json(c.captureOffset) }, { "blendDistance", c.blendDistance }, { "resolution", c.resolution }, { "priority", c.priority }, { "intensity", c.intensity }, { "normalize", c.normalize }, { "boxProjection", c.boxProjection }, { "excludeRadius", c.excludeRadius }, { "bakedAssetPath", c.bakedAssetPath } };
        }
        break;
    case ignite::CompType_WorldEnvironment:
        if (e.HasComponent<ignite::WorldEnvironment>())
        {
            const auto &c = e.GetComponent<ignite::WorldEnvironment>();
            const auto &atmo = c.atmosphereParams;
            const auto &vf = c.volumetricFog;
            const auto &vc = c.volumetricClouds;
            j = {
                { "hdrHandle", static_cast<uint64_t>(c.hdrHandle) },
                { "skyType", static_cast<int>(c.skyType) },
                { "exposure", c.exposure }, { "gamma", c.gamma }, { "ambient", c.ambient }, { "enableIBL", c.enableIBL },
                { "fogDensity", c.fogDensity }, { "fogColor", Vec4Json(c.fogColor) }, { "fogStart", c.fogStart }, { "fogEnd", c.fogEnd },
                { "vfogEnabled", vf.enabled }, { "vfogDensity", vf.density }, { "vfogAnisotropy", vf.anisotropy },
                { "cloudsEnabled", vc.enabled }, { "cloudsCoverage", vc.coverage }, { "cloudsDensity", vc.density },
                { "atmosphere", {
                    { "rayleighScattering", Vec3Json(atmo.rayleighScattering) },
                    { "mieScattering", Vec3Json(atmo.mieScattering) },
                    { "rayleighDensityH", atmo.rayleighDensityH },
                    { "mieDensityH", atmo.mieDensityH },
                    { "mieG", atmo.mieG },
                    { "planetRadius", atmo.planetRadius },
                    { "atmosphereRadius", atmo.atmosphereRadius },
                    { "groundAlbedo", Vec3Json(atmo.groundAlbedo) }
                } },
                { "volumetricFog", {
                    { "enabled", vf.enabled },
                    { "density", vf.density },
                    { "scattering", vf.scattering },
                    { "absorption", vf.absorption },
                    { "anisotropy", vf.anisotropy },
                    { "heightFalloff", vf.heightFalloff },
                    { "heightOffset", vf.heightOffset },
                    { "maxDistance", vf.maxDistance },
                    { "lightShaftIntensity", vf.lightShaftIntensity },
                    { "temporalBlend", vf.temporalBlend },
                    { "albedo", Vec3Json(vf.albedo) }
                } },
                { "volumetricClouds", {
                    { "enabled", vc.enabled },
                    { "coverage", vc.coverage },
                    { "density", vc.density },
                    { "cloudBottomAltitude", vc.cloudBottomAltitude },
                    { "cloudTopAltitude", vc.cloudTopAltitude },
                    { "scale", vc.scale },
                    { "detailScale", vc.detailScale },
                    { "windSpeed", vc.windSpeed },
                    { "windDirection", Vec2Json(vc.windDirection) },
                    { "silverLiningIntensity", vc.silverLiningIntensity },
                    { "ambientIntensity", vc.ambientIntensity },
                    { "cloudColor", Vec3Json(vc.cloudColor) },
                    { "maxDistance", vc.maxDistance },
                    { "temporalBlend", vc.temporalBlend }
                } }
            };
        }
        break;
    case ignite::CompType_Rigidbody:
        if (e.HasComponent<ignite::RigidbodyComponent>())
        {
            const auto &c = e.GetComponent<ignite::RigidbodyComponent>();
            j = {
                { "bodyType", static_cast<int>(c.bodyType) },
                { "motionQuality", static_cast<int>(c.motionQuality) },
                { "layer", c.layer }, { "mass", c.mass }, { "gravityFactor", c.gravityFactor },
                { "linearDamping", c.linearDamping }, { "angularDamping", c.angularDamping },
                { "friction", c.friction }, { "restitution", c.restitution },
                { "useGravity", c.useGravity }, { "isSensor", c.isSensor }, { "allowSleeping", c.allowSleeping },
                { "rotateX", c.rotateX }, { "rotateY", c.rotateY }, { "rotateZ", c.rotateZ },
                { "moveX", c.moveX }, { "moveY", c.moveY }, { "moveZ", c.moveZ },
                { "centerMass", Vec3Json(c.centerMass) }
            };
        }
        break;
    case ignite::CompType_BoxCollider:
        if (e.HasComponent<ignite::BoxColliderComponent>())
        {
            const auto &c = e.GetComponent<ignite::BoxColliderComponent>();
            j = { { "center", Vec3Json(c.center) }, { "scale", Vec3Json(c.scale) }, { "editBounds", c.editBounds } };
        }
        break;
    case ignite::CompType_PlaneCollider:
        if (e.HasComponent<ignite::PlaneColliderComponent>())
        {
            const auto &c = e.GetComponent<ignite::PlaneColliderComponent>();
            j = { { "center", Vec3Json(c.center) }, { "scale", Vec3Json(c.scale) }, { "editBounds", c.editBounds } };
        }
        break;
    case ignite::CompType_SphereCollider:
        if (e.HasComponent<ignite::SphereColliderComponent>())
        {
            const auto &c = e.GetComponent<ignite::SphereColliderComponent>();
            j = { { "center", Vec3Json(c.center) }, { "radius", c.radius }, { "editBounds", c.editBounds } };
        }
        break;
    case ignite::CompType_CapsuleCollider:
        if (e.HasComponent<ignite::CapsuleColliderComponent>())
        {
            const auto &c = e.GetComponent<ignite::CapsuleColliderComponent>();
            j = { { "center", Vec3Json(c.center) }, { "radius", c.radius }, { "height", c.height }, { "editBounds", c.editBounds } };
        }
        break;
    case ignite::CompType_MeshCollider:
        if (e.HasComponent<ignite::MeshColliderComponent>())
        {
            const auto &c = e.GetComponent<ignite::MeshColliderComponent>();
            j = { { "center", Vec3Json(c.center) }, { "convex", c.convex }, { "vertexCount", c.vertices.size() }, { "indexCount", c.indices.size() } };
        }
        break;
    case ignite::CompType_HeightFieldCollider:
        if (e.HasComponent<ignite::HeightFieldColliderComponent>())
        {
            const auto &c = e.GetComponent<ignite::HeightFieldColliderComponent>();
            j = { { "center", Vec3Json(c.center) }, { "sampleCount", c.sampleCount }, { "scale", Vec3Json(c.scale) } };
        }
        break;
    case ignite::CompType_CharacterController:
        if (e.HasComponent<ignite::CharacterControllerComponent>())
        {
            const auto &c = e.GetComponent<ignite::CharacterControllerComponent>();
            j = {
                { "center", Vec3Json(c.center) },
                { "radius", c.radius },
                { "height", c.height },
                { "maxStepHeight", c.maxStepHeight },
                { "stickToFloorStepDown", c.stickToFloorStepDown },
                { "maxSlopeAngle", c.maxSlopeAngle },
                { "mass", c.mass },
                { "friction", c.friction },
                { "gravityFactor", c.gravityFactor },
                { "layer", c.layer },
                { "coyoteTime", c.coyoteTime },
                { "jumpBufferTime", c.jumpBufferTime },
                { "airControlFactor", c.airControlFactor },
                { "slopeSlideSpeed", c.slopeSlideSpeed },
                { "inheritMovingPlatformRotation", c.inheritMovingPlatformRotation },
                { "rootMotionMode", static_cast<int>(c.rootMotionMode) },
                { "editBounds", c.editBounds }
            };
        }
        break;
    case ignite::CompType_PhysicsJoint:
        if (e.HasComponent<ignite::PhysicsJointComponent>())
        {
            const auto &c = e.GetComponent<ignite::PhysicsJointComponent>();
            j = { { "connectedEntity", static_cast<uint64_t>(c.connectedEntity) }, { "type", static_cast<int>(c.desc.type) }, { "space", static_cast<int>(c.desc.space) }, { "enabled", c.desc.enabled }, { "autoConfigureConnected", c.desc.autoConfigureConnected }, { "localAnchorA", Vec3Json(c.desc.localAnchorA) }, { "localAnchorB", Vec3Json(c.desc.localAnchorB) }, { "breakForce", c.desc.breakForce }, { "breakTorque", c.desc.breakTorque }, { "enableLimits", c.desc.enableLimits }, { "limitsMin", c.desc.limitsMin }, { "limitsMax", c.desc.limitsMax }, { "enableSpring", c.desc.enableSpring }, { "springFrequency", c.desc.springFrequency }, { "springDamping", c.desc.springDamping } };
        }
        break;
    case ignite::CompType_Vehicle:
        if (e.HasComponent<ignite::VehicleComponent>())
        {
            const auto &c = e.GetComponent<ignite::VehicleComponent>();
            Json wheelsJson = Json::array();
            for (const auto &w : c.desc.wheels)
            {
                wheelsJson.push_back({
                    { "attachmentPoint", Vec3Json(w.attachmentPoint) },
                    { "suspensionMinLength", w.suspensionMinLength },
                    { "suspensionMaxLength", w.suspensionMaxLength },
                    { "suspensionFrequency", w.suspensionFrequency },
                    { "suspensionDamping", w.suspensionDamping },
                    { "radius", w.radius },
                    { "width", w.width },
                    { "maxSteerAngle", w.maxSteerAngle },
                    { "maxBrakeTorque", w.maxBrakeTorque },
                    { "maxHandBrakeTorque", w.maxHandBrakeTorque },
                    { "driven", w.driven }
                });
            }
            j = {
                { "enabled", c.enabled },
                { "speedKmh", c.runtimeSpeedKmh },
                { "rpm", c.runtimeEngineRPM },
                { "gear", c.runtimeGear },
                { "up", Vec3Json(c.desc.up) },
                { "forward", Vec3Json(c.desc.forward) },
                { "maxPitchRollAngle", c.desc.maxPitchRollAngle },
                { "maxEngineTorque", c.desc.maxEngineTorque },
                { "minRPM", c.desc.minRPM },
                { "maxRPM", c.desc.maxRPM },
                { "differentialRatio", c.desc.differentialRatio },
                { "wheels", wheelsJson }
            };
        }
        break;
    case ignite::CompType_Ragdoll:
        if (e.HasComponent<ignite::RagdollComponent>())
        {
            const auto &c = e.GetComponent<ignite::RagdollComponent>();
            Json bonesJson = Json::array();
            for (const auto &bc : c.boneConfigs)
            {
                bonesJson.push_back({
                    { "jointIndex", bc.jointIndex },
                    { "jointName", bc.jointName },
                    { "halfExtents", Vec3Json(bc.halfExtents) },
                    { "colliderOffset", Vec3Json(bc.colliderOffset) },
                    { "useCapsule", bc.useCapsule },
                    { "capsuleRadius", bc.capsuleRadius },
                    { "capsuleHalfHeight", bc.capsuleHalfHeight },
                    { "mass", bc.mass },
                    { "swingConeDeg", bc.swingConeDeg },
                    { "twistMinDeg", bc.twistMinDeg },
                    { "twistMaxDeg", bc.twistMaxDeg },
                    { "jointFriction", bc.jointFriction }
                });
            }
            j = {
                { "active", c.active },
                { "totalMass", c.totalMass },
                { "blendWeight", c.blendWeight },
                { "physicsLayer", c.physicsLayer },
                { "boneCount", c.boneConfigs.size() },
                { "boneConfigs", bonesJson }
            };
        }
        break;
    case ignite::CompType_Rigidbody2D:
        if (e.HasComponent<ignite::Rigidbody2DComponent>())
        {
            const auto &c = e.GetComponent<ignite::Rigidbody2DComponent>();
            j = { { "bodyType", static_cast<int>(c.bodyType) }, { "gravityScale", c.gravityScale }, { "linearDamping", c.linearDamping }, { "angularDamping", c.angularDamping }, { "fixedRotation", c.fixedRotation }, { "isAwake", c.isAwake }, { "isEnabled", c.isEnabled }, { "enableSleeping", c.enableSleeping } };
        }
        break;
    case ignite::CompType_BoxCollider2D:
        if (e.HasComponent<ignite::BoxCollider2DComponent>())
        {
            const auto &c = e.GetComponent<ignite::BoxCollider2DComponent>();
            j = { { "offset", Vec2Json(c.offset) }, { "size", Vec2Json(c.size) }, { "density", c.density }, { "friction", c.friction }, { "restitution", c.restitution }, { "isSensor", c.isSensor }, { "editBounds", c.editBounds } };
        }
        break;
    case ignite::CompType_CircleCollider2D:
        if (e.HasComponent<ignite::CircleCollider2DComponent>())
        {
            const auto &c = e.GetComponent<ignite::CircleCollider2DComponent>();
            j = { { "center", Vec2Json(c.center) }, { "radius", c.radius }, { "density", c.density }, { "friction", c.friction }, { "restitution", c.restitution }, { "isSensor", c.isSensor }, { "editBounds", c.editBounds } };
        }
        break;
    case ignite::CompType_Animator2D:
        if (e.HasComponent<ignite::Animator2DComponent>())
        {
            const auto &c = e.GetComponent<ignite::Animator2DComponent>();
            j = { { "controllerHandle", static_cast<uint64_t>(c.controllerHandle) }, { "currentState", c.currentStateName } };
        }
        break;
    case ignite::CompType_AudioSource:
        if (e.HasComponent<ignite::AudioSourceComponent>())
        {
            const auto &c = e.GetComponent<ignite::AudioSourceComponent>();
            j = {
                { "handle", static_cast<uint64_t>(c.handle) }, { "volume", c.volume }, { "pitch", c.pitch },
                { "pan", c.pan }, { "playOnStart", c.playOnStart }, { "loop", c.loop }, { "spatial", c.spatial },
                { "minDistance", c.minDistance }, { "maxDistance", c.maxDistance },
                { "rolloffMode", static_cast<int>(c.rolloffMode) },
                { "mixerBus", c.mixerBus },
                { "enableOcclusion", c.enableOcclusion },
                { "occlusionStrength", c.occlusionStrength },
                { "occlusionSmoothSpeed", c.occlusionSmoothSpeed }
            };
        }
        break;
    case ignite::CompType_AudioListener:
        if (e.HasComponent<ignite::AudioListenerComponent>())
        {
            const auto &c = e.GetComponent<ignite::AudioListenerComponent>();
            j = { { "enabled", c.enabled }, { "primary", c.primary }, { "dopplerScale", c.dopplerScale }, { "distanceFactor", c.distanceFactor }, { "rolloffScale", c.rolloffScale } };
        }
        break;
    case ignite::CompType_Script:
        if (e.HasComponent<ignite::ScriptComponent>())
        {
            const auto &c = e.GetComponent<ignite::ScriptComponent>();
            Json fieldDefs = Json::array();
            Json fieldsObj = Json::object();

            auto serializeInstanceFieldValue = [](const ignite::ScriptField &def, const ignite::ScriptInstanceField &inst) -> Json
            {
                switch (def.Type)
                {
                case ignite::ScriptFieldType::Bool:    return inst.GetValue<bool>();
                case ignite::ScriptFieldType::Byte:    return static_cast<int>(inst.GetValue<uint8_t>());
                case ignite::ScriptFieldType::SByte:   return static_cast<int>(inst.GetValue<int8_t>());
                case ignite::ScriptFieldType::Short:   return static_cast<int>(inst.GetValue<int16_t>());
                case ignite::ScriptFieldType::UShort:  return static_cast<int>(inst.GetValue<uint16_t>());
                case ignite::ScriptFieldType::Int:     return inst.GetValue<int32_t>();
                case ignite::ScriptFieldType::UInt:    return inst.GetValue<uint32_t>();
                case ignite::ScriptFieldType::Long:    return inst.GetValue<int64_t>();
                case ignite::ScriptFieldType::ULong:   return inst.GetValue<uint64_t>();
                case ignite::ScriptFieldType::Float:   return inst.GetValue<float>();
                case ignite::ScriptFieldType::Double:  return inst.GetValue<double>();
                case ignite::ScriptFieldType::String:  return inst.GetValue<std::string>();
                case ignite::ScriptFieldType::Vector2: { auto v = inst.GetValue<glm::vec2>(); return Json::array({ v.x, v.y }); }
                case ignite::ScriptFieldType::Vector3: { auto v = inst.GetValue<glm::vec3>(); return Json::array({ v.x, v.y, v.z }); }
                case ignite::ScriptFieldType::Vector4:
                case ignite::ScriptFieldType::Color:   { auto v = inst.GetValue<glm::vec4>(); return Json::array({ v.x, v.y, v.z, v.w }); }
                case ignite::ScriptFieldType::Enum:    return inst.GetValue<int32_t>();
                case ignite::ScriptFieldType::Entity:
                case ignite::ScriptFieldType::Asset:   return inst.GetValue<uint64_t>();
                default: return nullptr;
                }
            };

            if (ignite::ScriptEngine *se = ignite::ScriptEngine::GetInstance(); se && se->IsEntityClassExists(c.className))
            {
                if (Ref<ignite::ScriptClass> sc = se->GetEntityClassByName(c.className))
                {
                    const auto &defsMap = sc->GetFields();
                    const auto &defaultsMap = sc->GetDefaultFields();
                    const auto *instMap = sc->GetInstanceFieldsById(e.GetUUID());
                    std::vector<std::string> names = sc->GetOrderedFieldNames();
                    if (names.empty())
                    {
                        for (const auto &[fn, _] : defsMap)
                            names.push_back(fn);
                    }
                    for (const std::string &fn : names)
                    {
                        auto it = defsMap.find(fn);
                        if (it == defsMap.end())
                            continue;
                        const auto &fd = it->second;
                        if (!fd.IsPublic && !fd.HasSerializeFieldAttribute)
                            continue;
                        Json d = {
                            { "name", fn },
                            { "type", ignite::ScriptFieldTypeToString(fd.Type) },
                            { "managedTypeName", fd.ManagedTypeName },
                            { "uiType", fd.uiType == ignite::FieldUIType::Slider ? "Slider" : "Default" },
                            { "minValue", fd.minValue },
                            { "maxValue", fd.maxValue },
                            { "hasMin", fd.minValue > -FLT_MAX * 0.5f },
                            { "hasMax", fd.maxValue < FLT_MAX * 0.5f },
                            { "speed", fd.speed },
                            { "enumNames", fd.EnumNames },
                            { "enumValues", fd.EnumValues }
                        };
                        if (defaultsMap.contains(fn))
                            d["defaultValue"] = serializeInstanceFieldValue(fd, defaultsMap.at(fn));
                        fieldDefs.push_back(d);

                        if (instMap && instMap->contains(fn))
                            fieldsObj[fn] = serializeInstanceFieldValue(fd, instMap->at(fn));
                        else if (defaultsMap.contains(fn))
                            fieldsObj[fn] = serializeInstanceFieldValue(fd, defaultsMap.at(fn));
                    }
                }
            }

            ignite::AssetHandle effectiveHandle = c.scriptHandle;
            if (effectiveHandle == ignite::AssetHandle(0) && !c.className.empty() && c.className != "EMPTY")
            {
                effectiveHandle = ignite::ScriptEngine::FindScriptAssetHandleForClass(c.className);
            }

            Json availableScripts = Json::array();
            std::unordered_set<std::string> seenClasses;
            if (auto *am = ignite::AssetManager::GetInstance())
            {
                const ignite::AssetRegistrySnapshotData snap = am->GetAssetRegistrySnapshot();
                for (const auto &entry : snap.entries)
                {
                    if (entry.type != ignite::AssetType::CSharpScript || entry.filepath.empty())
                        continue;
                    std::string resolvedClass = ignite::ScriptEngine::ResolveClassNameFromScriptAsset(entry.handle);
                    if (resolvedClass.empty())
                        resolvedClass = std::filesystem::path(entry.filepath).stem().string();
                    // Only list scripts that are known Entity classes (when assembly is loaded) or derive from Entity/source fallback.
                    const bool include = (!ignite::ScriptEngine::GetInstance() || ignite::ScriptEngine::GetEntityClasses().empty())
                        || ignite::ScriptEngine::IsEntityClassExists(resolvedClass);
                    if (!include)
                        continue;
                    seenClasses.insert(resolvedClass);
                    availableScripts.push_back({
                        { "handle", static_cast<uint64_t>(entry.handle) },
                        { "className", resolvedClass },
                        { "path", entry.filepath }
                    });
                }
            }
            if (ignite::ScriptEngine *se = ignite::ScriptEngine::GetInstance())
            {
                for (const auto &[clsName, _] : se->GetEntityClasses())
                {
                    if (seenClasses.contains(clsName))
                        continue;
                    availableScripts.push_back({
                        { "handle", static_cast<uint64_t>(0) },
                        { "className", clsName },
                        { "path", "" }
                    });
                }
            }
            std::sort(availableScripts.begin(), availableScripts.end(), [](const Json &a, const Json &b) {
                return a.value("className", std::string{}) < b.value("className", std::string{});
            });

            j = {
                { "scriptHandle", static_cast<uint64_t>(effectiveHandle) },
                { "className", c.className },
                { "availableScripts", availableScripts },
                { "fieldDefs", fieldDefs },
                { "fields", fieldsObj }
            };
        }
        break;
    case ignite::CompType_LuaScript:
        if (e.HasComponent<ignite::LuaScriptComponent>())
        {
            const auto &c = e.GetComponent<ignite::LuaScriptComponent>();
            auto luaValueToJson = [](const ignite::LuaFieldValue &val) -> Json
            {
                return std::visit([](const auto &v) -> Json
                {
                    using T = std::decay_t<decltype(v)>;
                    if constexpr (std::is_same_v<T, std::monostate>) return nullptr;
                    else if constexpr (std::is_same_v<T, glm::vec2>) return Json::array({ v.x, v.y });
                    else if constexpr (std::is_same_v<T, glm::vec3>) return Json::array({ v.x, v.y, v.z });
                    else if constexpr (std::is_same_v<T, glm::vec4>) return Json::array({ v.x, v.y, v.z, v.w });
                    else return v;
                }, val);
            };

            std::filesystem::path resolvedPath = c.scriptPath;
            if (resolvedPath.empty() && c.scriptHandle != ignite::AssetHandle(0))
            {
                if (auto *am = ignite::AssetManager::GetInstance())
                {
                    const auto &meta = am->GetMetaData(c.scriptHandle);
                    resolvedPath = meta.filepath;
                }
            }

            std::filesystem::path absPath = resolvedPath;
            if (!resolvedPath.empty() && !resolvedPath.is_absolute())
            {
                if (Ref<ignite::Project> proj = ignite::Project::GetActive())
                {
                    auto pAsset = proj->GetAssetDirectory() / resolvedPath;
                    auto pProj = proj->GetDirectory() / resolvedPath;
                    if (std::filesystem::exists(pAsset)) absPath = pAsset;
                    else if (std::filesystem::exists(pProj)) absPath = pProj;
                }
            }

            Json fieldDefs = Json::array();
            Json fieldsObj = Json::object();
            if (!absPath.empty() && std::filesystem::exists(absPath))
            {
                auto defs = ignite::lua::Script::GetOrInspectFields(absPath);
                for (const auto &fd : defs)
                {
                    Json d = {
                        { "name", fd.name },
                        { "type", ignite::ScriptFieldTypeToString(fd.type) },
                        { "uiType", fd.uiType == ignite::FieldUIType::Slider ? "Slider" : "Default" },
                        { "minValue", fd.minValue },
                        { "maxValue", fd.maxValue },
                        { "hasMin", fd.hasMin },
                        { "hasMax", fd.hasMax },
                        { "speed", fd.speed },
                        { "enumNames", fd.enumNames },
                        { "assetTypeFilter", fd.assetTypeFilter },
                        { "tooltip", fd.tooltip },
                        { "defaultValue", luaValueToJson(fd.defaultValue) }
                    };
                    fieldDefs.push_back(d);

                    if (auto it = c.fields.find(fd.name); it != c.fields.end())
                        fieldsObj[fd.name] = luaValueToJson(it->second.value);
                    else
                        fieldsObj[fd.name] = luaValueToJson(fd.defaultValue);
                }
            }

            for (const auto &[name, field] : c.fields)
            {
                if (!fieldsObj.contains(name))
                    fieldsObj[name] = luaValueToJson(field.value);
            }

            j = {
                { "scriptHandle", static_cast<uint64_t>(c.scriptHandle) },
                { "scriptPath", resolvedPath.generic_string() },
                { "fieldDefs", fieldDefs },
                { "fields", fieldsObj }
            };
        }
        break;
    case ignite::CompType_Terrain:
        if (e.HasComponent<ignite::TerrainComponent>())
        {
            const auto &c = e.GetComponent<ignite::TerrainComponent>();
            j = { { "resolution", c.resolution }, { "worldSize", c.worldSize }, { "maxHeight", c.maxHeight }, { "noiseFrequency", c.noiseFrequency }, { "noiseSeed", c.noiseSeed }, { "chunkCount", c.chunkCount }, { "lodLevels", c.lodLevels }, { "lodMaxPixelError", c.lodMaxPixelError }, { "lodBias", c.lodBias }, { "enableFrustumCulling", c.enableFrustumCulling }, { "enableHiZCulling", c.enableHiZCulling }, { "foliageEnabled", c.foliageEnabled }, { "heightmapHandle", static_cast<uint64_t>(c.heightmapHandle) }, { "materialHandle", static_cast<uint64_t>(c.materialHandle) } };
        }
        break;
    case ignite::CompType_ParticleSystem:
        if (e.HasComponent<ignite::ParticleSystemComponent>())
        {
            const auto &c = e.GetComponent<ignite::ParticleSystemComponent>();
            j = { { "isPlaying", c.isPlaying }, { "type", static_cast<int>(c.settings.type) }, { "blendMode", static_cast<int>(c.settings.blendMode) }, { "maxParticles", c.settings.maxParticles }, { "emissionRate", c.settings.emissionRate }, { "lifetimeMin", c.settings.lifetimeMin }, { "lifetimeMax", c.settings.lifetimeMax }, { "drag", c.settings.drag }, { "spawnRadius", c.settings.spawnRadius }, { "startColor", Vec4Json(c.settings.startColor) }, { "endColor", Vec4Json(c.settings.endColor) }, { "startSize", Vec2Json(c.settings.startSize) }, { "endSize", Vec2Json(c.settings.endSize) }, { "acceleration", Vec3Json(c.settings.acceleration) }, { "textureHandle", static_cast<uint64_t>(c.settings.textureHandle) } };
        }
        break;
    case ignite::CompType_NetworkIdentity:
        if (e.HasComponent<ignite::NetworkIdentityComponent>())
        {
            const auto &c = e.GetComponent<ignite::NetworkIdentityComponent>();
            j = { { "netId", c.netId }, { "ownerClient", c.ownerClient }, { "isLocalPlayer", c.isLocalPlayer }, { "replicate", c.replicate }, { "prefab", c.prefab } };
        }
        break;
    case ignite::CompType_Prefab:
        if (e.HasComponent<ignite::PrefabComponent>())
        {
            const auto &c = e.GetComponent<ignite::PrefabComponent>();
            j = { { "prefabHandle", static_cast<uint64_t>(c.prefabHandle) }, { "prefabEntityUUID", static_cast<uint64_t>(c.prefabEntityUUID) }, { "isRoot", c.isRoot } };
        }
        break;
    case ignite::CompType_NavMesh:
        if (e.HasComponent<ignite::NavMeshComponent>())
        {
            const auto &c = e.GetComponent<ignite::NavMeshComponent>();
            j = { { "drawDebug", c.drawDebug }, { "autoBakeOnStart", c.autoBakeOnStart }, { "cellSize", c.settings.cellSize }, { "agentRadius", c.settings.agentRadius }, { "agentHeight", c.settings.agentHeight }, { "maxSlopeDegrees", c.settings.maxSlopeDegrees }, { "maxStepHeight", c.settings.maxStepHeight }, { "layerMask", c.settings.layerMask }, { "staticOnly", c.settings.staticOnly }, { "skipSensors", c.settings.skipSensors }, { "includeWithoutRigidbody", c.settings.includeWithoutRigidbody }, { "boundsMin", Vec3Json(c.settings.boundsMin) }, { "boundsMax", Vec3Json(c.settings.boundsMax) }, { "isBuilt", c.navMesh && c.navMesh->IsBuilt() }, { "nodeCount", c.navMesh ? c.navMesh->GetNodeCount() : 0 } };
        }
        break;
    case ignite::CompType_NavAgent:
        if (e.HasComponent<ignite::NavAgentComponent>())
        {
            const auto &c = e.GetComponent<ignite::NavAgentComponent>();
            j = { { "radius", c.radius }, { "height", c.height }, { "maxSpeed", c.maxSpeed }, { "acceleration", c.acceleration }, { "stoppingDistance", c.stoppingDistance }, { "avoidanceWeight", c.avoidanceWeight }, { "autoRotate", c.autoRotate }, { "useRootMotion", c.useRootMotion }, { "angularSpeed", c.angularSpeed }, { "drawDebug", c.drawDebug } };
        }
        break;
    case ignite::CompType_BehaviorTree:
        if (e.HasComponent<ignite::BehaviorTreeComponent>())
        {
            const auto &c = e.GetComponent<ignite::BehaviorTreeComponent>();
            j = {
                { "enabled", c.enabled },
                { "autoUpdatePerception", c.autoUpdatePerception },
                { "tickInterval", c.tickInterval },
                { "treeName", c.treeName },
                { "perceptionTargetUUID", static_cast<uint64_t>(c.perceptionTargetUUID) },
                { "sightRange", c.perception.config.sightRange },
                { "sightHalfAngleDeg", c.perception.config.sightHalfAngleDeg },
                { "eyeHeight", c.perception.config.eyeHeight },
                { "targetHeightOffset", c.perception.config.targetHeightOffset },
                { "hearingRange", c.perception.config.hearingRange },
                { "alertDecaySeconds", c.perception.config.alertDecaySeconds },
                { "soundDecaySeconds", c.perception.config.soundDecaySeconds }
            };
        }
        break;
    case ignite::CompType_Decal:
        if (e.HasComponent<ignite::DecalComponent>())
        {
            const auto &c = e.GetComponent<ignite::DecalComponent>();
            j = { { "albedoTexture", static_cast<uint64_t>(c.albedoTexture) }, { "normalTexture", static_cast<uint64_t>(c.normalTexture) }, { "roughnessTexture", static_cast<uint64_t>(c.roughnessTexture) }, { "tint", Vec4Json(c.tint) }, { "boxExtents", Vec3Json(c.boxExtents) }, { "opacity", c.opacity }, { "roughnessOverride", c.roughnessOverride }, { "metallicOverride", c.metallicOverride }, { "angleFadeThreshold", c.angleFadeThreshold }, { "sortPriority", c.sortPriority }, { "visible", c.visible }, { "lifetime", c.lifetime }, { "fadeOutDuration", c.fadeOutDuration } };
        }
        break;
    case ignite::CompType_VirtualCamera:
        if (e.HasComponent<ignite::VirtualCameraComponent>())
        {
            const auto &c = e.GetComponent<ignite::VirtualCameraComponent>();
            j = {
                { "priority", c.priority }, { "active", c.active }, { "mode", static_cast<int>(c.mode) },
                { "fov", c.fov }, { "nearClip", c.nearClip }, { "farClip", c.farClip },
                { "blendDuration", c.blendDuration }, { "blendCurve", static_cast<int>(c.blendCurve) },
                { "followTargetUUID", static_cast<uint64_t>(c.followTargetUUID) },
                { "lookAtTargetUUID", static_cast<uint64_t>(c.lookAtTargetUUID) },
                { "followOffset", Vec3Json(c.followOffset) }, { "damping", c.damping },
                { "dynamicFovOffset", c.dynamicFovOffset }, { "yaw", c.yaw }, { "pitch", c.pitch }
            };
        }
        break;
    case ignite::CompType_SpringArm:
        if (e.HasComponent<ignite::SpringArmComponent>())
        {
            const auto &c = e.GetComponent<ignite::SpringArmComponent>();
            j = {
                { "targetArmLength", c.targetArmLength }, { "currentArmLength", c.currentArmLength },
                { "probeRadius", c.probeRadius }, { "collisionLayerMask", c.collisionLayerMask },
                { "pullInSpeed", c.pullInSpeed }, { "easeOutSpeed", c.easeOutSpeed },
                { "minDitherDistance", c.minDitherDistance }, { "socketOffset", Vec3Json(c.socketOffset) }
            };
        }
        break;
    case ignite::CompType_TimeDilation:
        if (e.HasComponent<ignite::TimeDilationComponent>())
        {
            const auto &c = e.GetComponent<ignite::TimeDilationComponent>();
            j = { { "localTimeScale", c.localTimeScale }, { "group", static_cast<int>(c.group) } };
        }
        break;
    case ignite::CompType_GameplayTag:
        if (e.HasComponent<ignite::GameplayTagComponent>())
        {
            const auto &c = e.GetComponent<ignite::GameplayTagComponent>();
            std::string csv;
            for (size_t i = 0; i < c.tags.size(); ++i) { if (i > 0) csv.push_back(','); csv += c.tags[i]; }
            j = { { "tagsCsv", csv } };
        }
        break;
    case ignite::CompType_VfxEffect:
        if (e.HasComponent<ignite::VfxEffectComponent>())
        {
            const auto &c = e.GetComponent<ignite::VfxEffectComponent>();
            j = { { "effectHandle", static_cast<uint64_t>(c.effectHandle) }, { "playOnStart", c.playOnStart }, { "loop", c.loop }, { "speed", c.speed }, { "scale", c.scale }, { "tint", Vec4Json(c.tint) }, { "dynamicInput", Vec4Json(c.dynamicInput) }, { "autoDestroy", c.autoDestroy } };
        }
        break;
    case ignite::CompType_TrailRenderer:
        if (e.HasComponent<ignite::TrailRendererComponent>())
        {
            const auto &c = e.GetComponent<ignite::TrailRendererComponent>();
            j = { { "emitting", c.emitting }, { "lifetime", c.lifetime }, { "minVertexDistance", c.minVertexDistance }, { "startWidth", c.startWidth }, { "endWidth", c.endWidth }, { "startColor", Vec4Json(c.startColor) }, { "endColor", Vec4Json(c.endColor) }, { "textureHandle", static_cast<uint64_t>(c.textureHandle) }, { "socketName", c.socketName }, { "offset", Vec3Json(c.offset) }, { "maxPoints", c.maxPoints }, { "additive", c.additive } };
        }
        break;
    case ignite::CompType_AudioReverbZone:
        if (e.HasComponent<ignite::AudioReverbZoneComponent>())
        {
            const auto &c = e.GetComponent<ignite::AudioReverbZoneComponent>();
            j = { { "enabled", c.enabled }, { "minDistance", c.minDistance }, { "maxDistance", c.maxDistance }, { "decayTime", c.decayTime }, { "earlyDelay", c.earlyDelay }, { "lateDelay", c.lateDelay }, { "highCut", c.highCut }, { "diffusion", c.diffusion }, { "density", c.density }, { "wetLevel", c.wetLevel }, { "dryLevel", c.dryLevel }, { "priority", c.priority } };
        }
        break;
    case ignite::CompType_SaveableEntity:
        if (e.HasComponent<ignite::SaveableEntityComponent>())
        {
            const auto &c = e.GetComponent<ignite::SaveableEntityComponent>();
            j = { { "saveKey", c.saveKey }, { "saveTransform", c.saveTransform }, { "saveVisibility", c.saveVisibility }, { "saveTags", c.saveTags }, { "customStateJson", c.customStateJson } };
        }
        break;
    case ignite::CompType_StreamingVolume:
        if (e.HasComponent<ignite::StreamingVolumeComponent>())
        {
            const auto &c = e.GetComponent<ignite::StreamingVolumeComponent>();
            j = { { "targetCellId", static_cast<uint64_t>(c.targetCellId) }, { "loadOnEnter", c.loadOnEnter }, { "unloadOnExit", c.unloadOnExit }, { "triggerRadius", c.triggerRadius } };
        }
        break;
    default:
        break;
    }

    s_JsonResultBuffer = j.dump();
    return s_JsonResultBuffer.c_str();
}

IGN_API bool Ignite_Component_SetJson(uint64_t uuid, int componentType, const char *jsonStr)
{
    Ref<ignite::Scene> scene = helper::GetActiveScene();
    if (!scene || uuid == 0 || !jsonStr || !*jsonStr)
        return false;
    ignite::Entity e = ignite::SceneManager::GetEntity(scene.get(), ignite::UUID(uuid));
    if (!e.IsValid())
        return false;

    try
    {
        auto j = Json::parse(jsonStr);
        switch (componentType)
        {
        case ignite::CompType_Rendering:
            if (e.HasComponent<ignite::RenderingComponent>())
            {
                auto &c = e.GetComponent<ignite::RenderingComponent>();
                if (j.contains("visible")) c.visible = j["visible"].get<bool>();
                if (j.contains("mobility")) c.mobility = static_cast<ignite::EntityMobility>(std::clamp(j["mobility"].get<int>(), 0, 1));
                if (j.contains("castShadow")) c.castShadow = j["castShadow"].get<bool>();
                if (j.contains("receiveShadow")) c.receiveShadow = j["receiveShadow"].get<bool>();
                if (j.contains("contributeGI")) c.contributeGI = j["contributeGI"].get<bool>();
                if (j.contains("receiveGI")) c.receiveGI = j["receiveGI"].get<bool>();
            }
            break;
        case ignite::CompType_Arrow:
            if (e.HasComponent<ignite::ArrowComponent>())
            {
                auto &c = e.GetComponent<ignite::ArrowComponent>();
                ReadVec4(j, "color", c.color);
                if (j.contains("length") && ignite::validation::IsFiniteFloat(j["length"].get<float>()))
                    c.length = std::clamp(j["length"].get<float>(), 0.05f, 1000.0f);
                if (j.contains("headSize") && ignite::validation::IsFiniteFloat(j["headSize"].get<float>()))
                    c.headSize = std::clamp(j["headSize"].get<float>(), 0.01f, 100.0f);
                if (j.contains("editorOnly"))
                    c.editorOnly = j["editorOnly"].get<bool>();
            }
            break;
        case ignite::CompType_Widget:
            if (e.HasComponent<ignite::WidgetComponent>() && j.contains("widgetHandle"))
                e.GetComponent<ignite::WidgetComponent>().widgetHandle = ignite::AssetHandle(j["widgetHandle"].get<uint64_t>());
            break;
        case ignite::CompType_Camera:
            if (e.HasComponent<ignite::CameraComponent>())
            {
                auto &c = e.GetComponent<ignite::CameraComponent>();
                auto &camera = c.camera;
                if (j.contains("primary")) c.primary = j["primary"].get<bool>();
                if (j.contains("projectionType")) camera.projectionType = static_cast<ignite::ProjectionType>(std::clamp(j["projectionType"].get<int>(), 0, 1));
                if (j.contains("fov")) camera.fov = j["fov"].get<float>();
                if (j.contains("nearPlane")) camera.nearPlane = j["nearPlane"].get<float>();
                if (j.contains("farPlane")) camera.farPlane = j["farPlane"].get<float>();
                if (j.contains("orthoSize")) camera.orthoSize = j["orthoSize"].get<float>();
                if (j.contains("aspectPreset")) camera.SetAspectRatioPreset(static_cast<ignite::SceneCamera::AspectRatioPreset>(std::clamp(j["aspectPreset"].get<int>(), 0, 5)));

                if (j.contains("lens") && j["lens"].is_object())
                {
                    const auto &lensJson = j["lens"];
                    auto &lens = camera.lens;
                    if (lensJson.contains("enabledDOF")) lens.enabledDOF = lensJson["enabledDOF"].get<bool>();
                    if (lensJson.contains("focalLength")) lens.focalLength = lensJson["focalLength"].get<float>();
                    if (lensJson.contains("focalDistance")) lens.focalDistance = lensJson["focalDistance"].get<float>();
                    if (lensJson.contains("fStop")) lens.fStop = lensJson["fStop"].get<float>();
                    if (lensJson.contains("focusRange")) lens.focusRange = lensJson["focusRange"].get<float>();
                    if (lensJson.contains("blurAmount")) lens.blurAmount = lensJson["blurAmount"].get<float>();
                }

                const bool hasPostProcessing = j.contains("postProcessing") && j["postProcessing"].is_object();
                if (hasPostProcessing)
                {
                    const auto &ppJson = j["postProcessing"];
                    auto &pp = camera.postProcessing;
                    if (ppJson.contains("enableVignette")) pp.enableVignette = ppJson["enableVignette"].get<bool>();
                    if (ppJson.contains("enableChromAb")) pp.enableChromAb = ppJson["enableChromAb"].get<bool>();
                    if (ppJson.contains("enableBloom")) pp.enableBloom = ppJson["enableBloom"].get<bool>();
                    if (ppJson.contains("enableSSAO")) pp.enableSSAO = ppJson["enableSSAO"].get<bool>();
                    if (ppJson.contains("debugSSAO")) pp.debugSSAO = ppJson["debugSSAO"].get<bool>();
                    if (ppJson.contains("bloomIntensity")) pp.bloomIntensity = ppJson["bloomIntensity"].get<float>();
                    if (ppJson.contains("bloomThreshold")) pp.bloomThreshold = ppJson["bloomThreshold"].get<float>();
                    if (ppJson.contains("bloomKnee")) pp.bloomKnee = ppJson["bloomKnee"].get<float>();
                    if (ppJson.contains("bloomRadius")) pp.bloomRadius = ppJson["bloomRadius"].get<float>();
                    if (ppJson.contains("bloomIterations")) pp.bloomIterations = ppJson["bloomIterations"].get<int>();
                    if (ppJson.contains("vignetteRadius")) pp.vignetteRadius = ppJson["vignetteRadius"].get<float>();
                    if (ppJson.contains("vignetteSoftness")) pp.vignetteSoftness = ppJson["vignetteSoftness"].get<float>();
                    if (ppJson.contains("vignetteIntensity")) pp.vignetteIntensity = ppJson["vignetteIntensity"].get<float>();
                    ReadVec3(ppJson, "vignetteColor", pp.vignetteColor);
                    if (ppJson.contains("chromAbAmount")) pp.chromAbAmount = ppJson["chromAbAmount"].get<float>();
                    if (ppJson.contains("chromAbRadial")) pp.chromAbRadial = ppJson["chromAbRadial"].get<float>();
                    if (ppJson.contains("aoMode")) pp.aoMode = static_cast<ignite::AOMode>(std::clamp(ppJson["aoMode"].get<int>(), 0, 2));
                    if (ppJson.contains("aoRadius")) pp.aoRadius = ppJson["aoRadius"].get<float>();
                    if (ppJson.contains("aoBias")) pp.aoBias = ppJson["aoBias"].get<float>();
                    if (ppJson.contains("aoIntensity")) pp.aoIntensity = ppJson["aoIntensity"].get<float>();
                    if (ppJson.contains("aoPower")) pp.aoPower = ppJson["aoPower"].get<float>();
                    if (ppJson.contains("sampleMethod")) pp.sampleMethod = static_cast<ignite::SampleMethod>(std::clamp(ppJson["sampleMethod"].get<int>(), 0, 3));
                    if (ppJson.contains("taaProperties") && ppJson["taaProperties"].is_object() && ppJson["taaProperties"].contains("blendFactor"))
                        pp.taaProperties.blendFactor = ppJson["taaProperties"]["blendFactor"].get<float>();
                    if (ppJson.contains("msaaProperties") && ppJson["msaaProperties"].is_object() && ppJson["msaaProperties"].contains("sampleCount"))
                        pp.msaaProperties.sampleCount = ppJson["msaaProperties"]["sampleCount"].get<int>();
                    if (ppJson.contains("fxaaProperties") && ppJson["fxaaProperties"].is_object())
                    {
                        const auto &fxaaJson = ppJson["fxaaProperties"];
                        if (fxaaJson.contains("subpixQuality")) pp.fxaaProperties.subpixQuality = fxaaJson["subpixQuality"].get<float>();
                        if (fxaaJson.contains("edgeThreshold")) pp.fxaaProperties.edgeThreshold = fxaaJson["edgeThreshold"].get<float>();
                        if (fxaaJson.contains("edgeThresholdMin")) pp.fxaaProperties.edgeThresholdMin = fxaaJson["edgeThresholdMin"].get<float>();
                    }
                    if (ppJson.contains("renderScale")) pp.renderScale = ppJson["renderScale"].get<float>();
                    if (ppJson.contains("upscalingMode")) pp.upscalingMode = static_cast<ignite::UpscalingMode>(std::clamp(ppJson["upscalingMode"].get<int>(), 0, 3));
                    if (ppJson.contains("upscaleSharpness")) pp.upscaleSharpness = ppJson["upscaleSharpness"].get<float>();
                    if (ppJson.contains("tonemapMode")) pp.tonemapMode = static_cast<ignite::TonemapMode>(std::clamp(ppJson["tonemapMode"].get<int>(), 0, 4));
                    if (ppJson.contains("colorGrading") && ppJson["colorGrading"].is_object())
                    {
                        const auto &cgJson = ppJson["colorGrading"];
                        auto &cg = pp.colorGrading;
                        if (cgJson.contains("enabled")) cg.enabled = cgJson["enabled"].get<bool>();
                        if (cgJson.contains("exposure")) cg.exposure = cgJson["exposure"].get<float>();
                        if (cgJson.contains("gamma")) cg.gamma = cgJson["gamma"].get<float>();
                        if (cgJson.contains("temperature")) cg.temperature = cgJson["temperature"].get<float>();
                        if (cgJson.contains("tint")) cg.tint = cgJson["tint"].get<float>();
                        if (cgJson.contains("contrast")) cg.contrast = cgJson["contrast"].get<float>();
                        if (cgJson.contains("saturation")) cg.saturation = cgJson["saturation"].get<float>();
                        if (cgJson.contains("vibrance")) cg.vibrance = cgJson["vibrance"].get<float>();
                        ReadVec3(cgJson, "lift", cg.lift);
                        ReadVec3(cgJson, "gammaColor", cg.gammaColor);
                        ReadVec3(cgJson, "gain", cg.gain);
                        if (cgJson.contains("lutTextureHandle")) cg.lutTextureHandle = cgJson["lutTextureHandle"].get<uint64_t>();
                        if (cgJson.contains("lutIntensity")) cg.lutIntensity = cgJson["lutIntensity"].get<float>();
                    }
                    if (ppJson.contains("autoExposure") && ppJson["autoExposure"].is_object())
                    {
                        const auto &aeJson = ppJson["autoExposure"];
                        auto &ae = pp.autoExposure;
                        if (aeJson.contains("enabled")) ae.enabled = aeJson["enabled"].get<bool>();
                        if (aeJson.contains("minEV")) ae.minEV = aeJson["minEV"].get<float>();
                        if (aeJson.contains("maxEV")) ae.maxEV = aeJson["maxEV"].get<float>();
                        if (aeJson.contains("adaptSpeedUp")) ae.adaptSpeedUp = aeJson["adaptSpeedUp"].get<float>();
                        if (aeJson.contains("adaptSpeedDown")) ae.adaptSpeedDown = aeJson["adaptSpeedDown"].get<float>();
                        if (aeJson.contains("exposureCompensation")) ae.exposureCompensation = aeJson["exposureCompensation"].get<float>();
                    }
                }

                const glm::uvec2 viewportSize = camera.GetViewportSize();
                if (viewportSize.x > 0 && viewportSize.y > 0)
                    camera.UpdateProjection(viewportSize.x, viewportSize.y);
                c.dirty = true;
                // Per-camera PostProcessing (Bloom, Vignette, DOF, Color Grading) belongs solely
                // to this CameraComponent in the active scene. Do NOT propagate artistic camera
                // toggles into global SceneRenderSettings, m_EditorCamera, or GameSettings.ign.
                (void)hasPostProcessing;
            }
            break;
        case ignite::CompType_Sprite2D:
            if (e.HasComponent<ignite::Sprite2DComponent>())
            {
                auto &c = e.GetComponent<ignite::Sprite2DComponent>();
                if (j.contains("handle")) c.handle = ignite::AssetHandle(j["handle"].get<uint64_t>());
                if (j.contains("materialHandle")) c.materialHandle = ignite::AssetHandle(j["materialHandle"].get<uint64_t>());
                ReadVec4(j, "color", c.color);
                ReadVec2(j, "tilingFactor", c.tilingFactor);
                if (j.contains("flipX")) c.flipX = j["flipX"].get<bool>();
                if (j.contains("flipY")) c.flipY = j["flipY"].get<bool>();
            }
            break;
        case ignite::CompType_Circle2D:
            if (e.HasComponent<ignite::Circle2DComponent>())
            {
                auto &c = e.GetComponent<ignite::Circle2DComponent>();
                ReadVec4(j, "color", c.color);
                if (j.contains("thickness")) c.thickness = j["thickness"].get<float>();
                if (j.contains("fade")) c.fade = j["fade"].get<float>();
            }
            break;
        case ignite::CompType_PointLight2D:
            if (e.HasComponent<ignite::PointLight2DComponent>())
            {
                auto &c = e.GetComponent<ignite::PointLight2DComponent>();
                ReadVec4(j, "color", c.color);
                if (j.contains("radius")) c.radius = j["radius"].get<float>();
                if (j.contains("intensity")) c.intensity = j["intensity"].get<float>();
                if (j.contains("enabled")) c.enabled = j["enabled"].get<bool>();
            }
            break;
        case ignite::CompType_Text:
            if (e.HasComponent<ignite::TextComponent>())
            {
                auto &c = e.GetComponent<ignite::TextComponent>();
                if (j.contains("fontHandle")) c.fontHandle = ignite::AssetHandle(j["fontHandle"].get<uint64_t>());
                if (j.contains("text")) c.text = j["text"].get<std::string>();
                ReadVec4(j, "color", c.color);
                if (j.contains("kerning")) c.kerning = j["kerning"].get<float>();
                if (j.contains("lineSpacing")) c.lineSpacing = j["lineSpacing"].get<float>();
                if (j.contains("fontSize")) c.fontSize = j["fontSize"].get<float>();
                if (j.contains("screenSpace")) c.screenSpace = j["screenSpace"].get<bool>();
                if (j.contains("billboard")) c.billboard = j["billboard"].get<bool>();
                if (j.contains("centerAlign")) c.centerAlign = j["centerAlign"].get<bool>();
            }
            break;
        case ignite::CompType_StaticMesh:
            if (e.HasComponent<ignite::StaticMeshComponent>())
            {
                auto &c = e.GetComponent<ignite::StaticMeshComponent>();
                if (j.contains("handle")) c.handle = ignite::AssetHandle(j["handle"].get<uint64_t>());
                if (j.contains("lodBias")) c.lodBias = j["lodBias"].get<float>();
                if (j.contains("materialOverrides") && j["materialOverrides"].is_array())
                {
                    c.materialOverrides.clear();
                    for (const auto &v : j["materialOverrides"])
                        c.materialOverrides.push_back(ignite::AssetHandle(v.get<uint64_t>()));
                }
            }
            break;
        case ignite::CompType_SkeletalMesh:
            if (e.HasComponent<ignite::SkeletalMeshComponent>())
            {
                auto &c = e.GetComponent<ignite::SkeletalMeshComponent>();
                if (j.contains("handle")) c.handle = ignite::AssetHandle(j["handle"].get<uint64_t>());
                if (j.contains("animatorHandle")) c.runtimeAnimatorHandle = ignite::AssetHandle(j["animatorHandle"].get<uint64_t>());
                if (j.contains("uniqueAnimator")) c.uniqueAnimator = j["uniqueAnimator"].get<bool>();
                if (j.contains("usePhysicsRootMotion")) c.usePhysicsRootMotion = j["usePhysicsRootMotion"].get<bool>();
                if (j.contains("materialOverrides") && j["materialOverrides"].is_array())
                {
                    c.materialOverrides.clear();
                    for (const auto &v : j["materialOverrides"])
                        c.materialOverrides.push_back(ignite::AssetHandle(v.get<uint64_t>()));
                }
            }
            break;
        case ignite::CompType_DirectionalLight:
            if (e.HasComponent<ignite::DirectionalLightComponent>())
            {
                auto &c = e.GetComponent<ignite::DirectionalLightComponent>();
                ReadVec4(j, "color", c.color);
                if (j.contains("intensity")) c.intensity = j["intensity"].get<float>();
                if (j.contains("angularRadius")) c.angularRadius = j["angularRadius"].get<float>();
                if (j.contains("shadowStrength")) c.shadowStrength = j["shadowStrength"].get<float>();
                if (j.contains("shadowMinBias")) c.shadowMinBias = j["shadowMinBias"].get<float>();
                if (j.contains("shadowMaxBias")) c.shadowMaxBias = j["shadowMaxBias"].get<float>();
                if (j.contains("pcfRadius")) c.pcfRadius = j["pcfRadius"].get<float>();
                if (j.contains("shadowDistance")) c.shadowDistance = j["shadowDistance"].get<float>();
                if (j.contains("shadowResolution"))
                {
                    c.shadowResolution = static_cast<uint32_t>(std::clamp(j["shadowResolution"].get<int>(), 0, 4));
                    if (s_EmbeddedApp && s_EmbeddedApp->GetEditorHostLayer())
                    {
                        auto *host = s_EmbeddedApp->GetEditorHostLayer();
                        if (auto sr = host->GetSceneRenderer())
                        {
                            sr->sceneRenderSettings.SyncFromDirectionalLight(c.shadowResolution);
                            if (Ref<ignite::Project> project = ignite::Project::GetActive())
                                sr->sceneRenderSettings.SerializeToFile(project->GetDirectory() / "GameSettings.ign");
                        }
                    }
                }
                if (j.contains("cascadeShadow")) c.cascadeShadow = j["cascadeShadow"].get<bool>();
                if (j.contains("softShadows")) c.softShadows = j["softShadows"].get<bool>();
                if (j.contains("bakeIndirect")) c.bakeIndirect = j["bakeIndirect"].get<bool>();
            }
            break;
        case ignite::CompType_PointLight:
            if (e.HasComponent<ignite::PointLightComponent>())
            {
                auto &c = e.GetComponent<ignite::PointLightComponent>();
                ReadVec4(j, "color", c.color);
                if (j.contains("intensity")) c.intensity = j["intensity"].get<float>();
                if (j.contains("range")) c.range = j["range"].get<float>();
                if (j.contains("enabled")) c.enabled = j["enabled"].get<bool>();
                if (j.contains("bakeIndirect")) c.bakeIndirect = j["bakeIndirect"].get<bool>();
                if (j.contains("castShadow")) c.castShadow = j["castShadow"].get<bool>();
                if (j.contains("softShadows")) c.softShadows = j["softShadows"].get<bool>();
                if (j.contains("shadowStrength")) c.shadowStrength = j["shadowStrength"].get<float>();
                if (j.contains("shadowBias")) c.shadowBias = j["shadowBias"].get<float>();
            }
            break;
        case ignite::CompType_SpotLight:
            if (e.HasComponent<ignite::SpotLightComponent>())
            {
                auto &c = e.GetComponent<ignite::SpotLightComponent>();
                ReadVec4(j, "color", c.color);
                if (j.contains("intensity")) c.intensity = j["intensity"].get<float>();
                if (j.contains("range")) c.range = j["range"].get<float>();
                if (j.contains("innerConeAngle")) c.innerConeAngle = j["innerConeAngle"].get<float>();
                if (j.contains("outerConeAngle")) c.outerConeAngle = j["outerConeAngle"].get<float>();
                if (j.contains("enabled")) c.enabled = j["enabled"].get<bool>();
                if (j.contains("castShadow")) c.castShadow = j["castShadow"].get<bool>();
                if (j.contains("softShadows")) c.softShadows = j["softShadows"].get<bool>();
                if (j.contains("bakeIndirect")) c.bakeIndirect = j["bakeIndirect"].get<bool>();
            }
            break;
        case ignite::CompType_IrradianceVolume:
            if (e.HasComponent<ignite::IrradianceVolumeComponent>())
            {
                auto &c = e.GetComponent<ignite::IrradianceVolumeComponent>();
                ReadVec3(j, "extents", c.extents);
                if (j.contains("spacing")) c.spacing = j["spacing"].get<float>();
                if (j.contains("bounces")) c.bounces = j["bounces"].get<int>();
                if (j.contains("captureResolution")) c.captureResolution = j["captureResolution"].get<int>();
                if (j.contains("runtimeMode")) c.runtimeMode = std::clamp(j["runtimeMode"].get<int>(), 0, 2);
                if (j.contains("skyVisibilitySplit")) c.skyVisibilitySplit = j["skyVisibilitySplit"].get<bool>();
                if (j.contains("normalBias")) c.normalBias = j["normalBias"].get<float>();
                if (j.contains("viewBias")) c.viewBias = j["viewBias"].get<float>();
                if (j.contains("edgeFade")) c.edgeFade = j["edgeFade"].get<float>();
                if (j.contains("intensity")) c.intensity = j["intensity"].get<float>();
                if (j.contains("priority")) c.priority = j["priority"].get<int>();
                if (j.contains("dynamicRelight")) c.dynamicRelight = j["dynamicRelight"].get<bool>();
                if (j.contains("relightProbesPerFrame")) c.relightProbesPerFrame = std::clamp(j["relightProbesPerFrame"].get<uint32_t>(), 1u, 256u);
                if (j.contains("relightHysteresis")) c.relightHysteresis = std::clamp(j["relightHysteresis"].get<float>(), 0.0f, 0.99f);
            }
            break;
        case ignite::CompType_ReflectionProbe:
            if (e.HasComponent<ignite::ReflectionProbeComponent>())
            {
                auto &c = e.GetComponent<ignite::ReflectionProbeComponent>();
                ReadVec3(j, "influenceExtents", c.influenceExtents);
                ReadVec3(j, "projectionExtents", c.projectionExtents);
                ReadVec3(j, "captureOffset", c.captureOffset);
                if (j.contains("blendDistance")) c.blendDistance = j["blendDistance"].get<float>();
                if (j.contains("resolution")) c.resolution = j["resolution"].get<int>();
                if (j.contains("priority")) c.priority = j["priority"].get<int>();
                if (j.contains("intensity")) c.intensity = j["intensity"].get<float>();
                if (j.contains("normalize")) c.normalize = j["normalize"].get<bool>();
                if (j.contains("boxProjection")) c.boxProjection = j["boxProjection"].get<bool>();
                if (j.contains("excludeRadius")) c.excludeRadius = j["excludeRadius"].get<float>();
            }
            break;
        case ignite::CompType_WorldEnvironment:
            if (e.HasComponent<ignite::WorldEnvironment>())
            {
                auto &c = e.GetComponent<ignite::WorldEnvironment>();
                if (j.contains("hdrHandle")) c.hdrHandle = ignite::AssetHandle(j["hdrHandle"].get<uint64_t>());
                if (j.contains("skyType")) c.skyType = static_cast<ignite::SkyType>(std::clamp(j["skyType"].get<int>(), 0, 1));
                if (j.contains("exposure")) c.exposure = j["exposure"].get<float>();
                if (j.contains("gamma")) c.gamma = j["gamma"].get<float>();
                if (j.contains("ambient")) c.ambient = j["ambient"].get<float>();
                if (j.contains("enableIBL")) c.enableIBL = j["enableIBL"].get<bool>();
                if (j.contains("fogDensity")) c.fogDensity = j["fogDensity"].get<float>();
                ReadVec4(j, "fogColor", c.fogColor);
                if (j.contains("fogStart")) c.fogStart = j["fogStart"].get<float>();
                if (j.contains("fogEnd")) c.fogEnd = j["fogEnd"].get<float>();

                // Preserve the pre-nested inspector keys for older clients.
                if (j.contains("vfogEnabled")) c.volumetricFog.enabled = j["vfogEnabled"].get<bool>();
                if (j.contains("vfogDensity")) c.volumetricFog.density = j["vfogDensity"].get<float>();
                if (j.contains("vfogAnisotropy")) c.volumetricFog.anisotropy = j["vfogAnisotropy"].get<float>();
                if (j.contains("cloudsEnabled")) c.volumetricClouds.enabled = j["cloudsEnabled"].get<bool>();
                if (j.contains("cloudsCoverage")) c.volumetricClouds.coverage = j["cloudsCoverage"].get<float>();
                if (j.contains("cloudsDensity")) c.volumetricClouds.density = j["cloudsDensity"].get<float>();

                if (j.contains("atmosphere") && j["atmosphere"].is_object())
                {
                    const auto &atmoJson = j["atmosphere"];
                    auto &atmo = c.atmosphereParams;
                    ReadVec3(atmoJson, "rayleighScattering", atmo.rayleighScattering);
                    ReadVec3(atmoJson, "mieScattering", atmo.mieScattering);
                    if (atmoJson.contains("rayleighDensityH")) atmo.rayleighDensityH = atmoJson["rayleighDensityH"].get<float>();
                    if (atmoJson.contains("mieDensityH")) atmo.mieDensityH = atmoJson["mieDensityH"].get<float>();
                    if (atmoJson.contains("mieG")) atmo.mieG = atmoJson["mieG"].get<float>();
                    if (atmoJson.contains("planetRadius")) atmo.planetRadius = atmoJson["planetRadius"].get<float>();
                    if (atmoJson.contains("atmosphereRadius")) atmo.atmosphereRadius = atmoJson["atmosphereRadius"].get<float>();
                    ReadVec3(atmoJson, "groundAlbedo", atmo.groundAlbedo);
                }
                if (j.contains("volumetricFog") && j["volumetricFog"].is_object())
                {
                    const auto &fogJson = j["volumetricFog"];
                    auto &vf = c.volumetricFog;
                    if (fogJson.contains("enabled")) vf.enabled = fogJson["enabled"].get<bool>();
                    if (fogJson.contains("density")) vf.density = fogJson["density"].get<float>();
                    if (fogJson.contains("scattering")) vf.scattering = fogJson["scattering"].get<float>();
                    if (fogJson.contains("absorption")) vf.absorption = fogJson["absorption"].get<float>();
                    if (fogJson.contains("anisotropy")) vf.anisotropy = fogJson["anisotropy"].get<float>();
                    if (fogJson.contains("heightFalloff")) vf.heightFalloff = fogJson["heightFalloff"].get<float>();
                    if (fogJson.contains("heightOffset")) vf.heightOffset = fogJson["heightOffset"].get<float>();
                    if (fogJson.contains("maxDistance")) vf.maxDistance = fogJson["maxDistance"].get<float>();
                    if (fogJson.contains("lightShaftIntensity")) vf.lightShaftIntensity = fogJson["lightShaftIntensity"].get<float>();
                    if (fogJson.contains("temporalBlend")) vf.temporalBlend = fogJson["temporalBlend"].get<float>();
                    ReadVec3(fogJson, "albedo", vf.albedo);
                }
                if (j.contains("volumetricClouds") && j["volumetricClouds"].is_object())
                {
                    const auto &cloudJson = j["volumetricClouds"];
                    auto &vc = c.volumetricClouds;
                    if (cloudJson.contains("enabled")) vc.enabled = cloudJson["enabled"].get<bool>();
                    if (cloudJson.contains("coverage")) vc.coverage = cloudJson["coverage"].get<float>();
                    if (cloudJson.contains("density")) vc.density = cloudJson["density"].get<float>();
                    if (cloudJson.contains("cloudBottomAltitude")) vc.cloudBottomAltitude = cloudJson["cloudBottomAltitude"].get<float>();
                    if (cloudJson.contains("cloudTopAltitude")) vc.cloudTopAltitude = cloudJson["cloudTopAltitude"].get<float>();
                    if (cloudJson.contains("scale")) vc.scale = cloudJson["scale"].get<float>();
                    if (cloudJson.contains("detailScale")) vc.detailScale = cloudJson["detailScale"].get<float>();
                    if (cloudJson.contains("windSpeed")) vc.windSpeed = cloudJson["windSpeed"].get<float>();
                    ReadVec2(cloudJson, "windDirection", vc.windDirection);
                    if (cloudJson.contains("silverLiningIntensity")) vc.silverLiningIntensity = cloudJson["silverLiningIntensity"].get<float>();
                    if (cloudJson.contains("ambientIntensity")) vc.ambientIntensity = cloudJson["ambientIntensity"].get<float>();
                    ReadVec3(cloudJson, "cloudColor", vc.cloudColor);
                    if (cloudJson.contains("maxDistance")) vc.maxDistance = cloudJson["maxDistance"].get<float>();
                    if (cloudJson.contains("temporalBlend")) vc.temporalBlend = cloudJson["temporalBlend"].get<float>();
                }

                c.dirtyEnvironment = true;
                if (j.contains("hdrHandle") || j.contains("skyType"))
                    c.gpuInitialized = false;
            }
            break;
        case ignite::CompType_Rigidbody:
            if (e.HasComponent<ignite::RigidbodyComponent>())
            {
                auto &c = e.GetComponent<ignite::RigidbodyComponent>();
                if (j.contains("bodyType")) c.bodyType = static_cast<ignite::physics::BodyType>(std::clamp(j["bodyType"].get<int>(), 0, 2));
                if (j.contains("motionQuality")) c.motionQuality = static_cast<ignite::physics::MotionQuality>(std::clamp(j["motionQuality"].get<int>(), 0, 1));
                if (j.contains("layer")) c.layer = j["layer"].get<uint32_t>();
                if (j.contains("mass")) c.mass = j["mass"].get<float>();
                if (j.contains("gravityFactor")) c.gravityFactor = j["gravityFactor"].get<float>();
                if (j.contains("linearDamping")) c.linearDamping = j["linearDamping"].get<float>();
                if (j.contains("angularDamping")) c.angularDamping = j["angularDamping"].get<float>();
                if (j.contains("friction")) c.friction = j["friction"].get<float>();
                if (j.contains("restitution")) c.restitution = j["restitution"].get<float>();
                if (j.contains("useGravity")) c.useGravity = j["useGravity"].get<bool>();
                if (j.contains("isSensor")) c.isSensor = j["isSensor"].get<bool>();
                if (j.contains("allowSleeping")) c.allowSleeping = j["allowSleeping"].get<bool>();
                if (j.contains("rotateX")) c.rotateX = j["rotateX"].get<bool>();
                if (j.contains("rotateY")) c.rotateY = j["rotateY"].get<bool>();
                if (j.contains("rotateZ")) c.rotateZ = j["rotateZ"].get<bool>();
                if (j.contains("moveX")) c.moveX = j["moveX"].get<bool>();
                if (j.contains("moveY")) c.moveY = j["moveY"].get<bool>();
                if (j.contains("moveZ")) c.moveZ = j["moveZ"].get<bool>();
                ReadVec3(j, "centerMass", c.centerMass);
            }
            break;
        case ignite::CompType_BoxCollider:
            if (e.HasComponent<ignite::BoxColliderComponent>())
            {
                auto &c = e.GetComponent<ignite::BoxColliderComponent>();
                ReadVec3(j, "center", c.center);
                ReadVec3(j, "scale", c.scale);
                if (j.contains("editBounds")) c.editBounds = j["editBounds"].get<bool>();
                c.dirty = true;
            }
            break;
        case ignite::CompType_PlaneCollider:
            if (e.HasComponent<ignite::PlaneColliderComponent>())
            {
                auto &c = e.GetComponent<ignite::PlaneColliderComponent>();
                ReadVec3(j, "center", c.center);
                ReadVec3(j, "scale", c.scale);
                if (j.contains("editBounds")) c.editBounds = j["editBounds"].get<bool>();
                c.dirty = true;
            }
            break;
        case ignite::CompType_SphereCollider:
            if (e.HasComponent<ignite::SphereColliderComponent>())
            {
                auto &c = e.GetComponent<ignite::SphereColliderComponent>();
                ReadVec3(j, "center", c.center);
                if (j.contains("radius")) c.radius = j["radius"].get<float>();
                if (j.contains("editBounds")) c.editBounds = j["editBounds"].get<bool>();
                c.dirty = true;
            }
            break;
        case ignite::CompType_CapsuleCollider:
            if (e.HasComponent<ignite::CapsuleColliderComponent>())
            {
                auto &c = e.GetComponent<ignite::CapsuleColliderComponent>();
                ReadVec3(j, "center", c.center);
                if (j.contains("radius")) c.radius = j["radius"].get<float>();
                if (j.contains("height")) c.height = j["height"].get<float>();
                if (j.contains("editBounds")) c.editBounds = j["editBounds"].get<bool>();
                c.dirty = true;
            }
            break;
        case ignite::CompType_MeshCollider:
            if (e.HasComponent<ignite::MeshColliderComponent>())
            {
                auto &c = e.GetComponent<ignite::MeshColliderComponent>();
                ReadVec3(j, "center", c.center);
                if (j.contains("convex")) c.convex = j["convex"].get<bool>();
            }
            break;
        case ignite::CompType_HeightFieldCollider:
            if (e.HasComponent<ignite::HeightFieldColliderComponent>())
            {
                auto &c = e.GetComponent<ignite::HeightFieldColliderComponent>();
                ReadVec3(j, "center", c.center);
                ReadVec3(j, "scale", c.scale);
            }
            break;
        case ignite::CompType_CharacterController:
            if (e.HasComponent<ignite::CharacterControllerComponent>())
            {
                auto &c = e.GetComponent<ignite::CharacterControllerComponent>();
                ReadVec3(j, "center", c.center);
                if (j.contains("radius")) c.radius = j["radius"].get<float>();
                if (j.contains("height")) c.height = j["height"].get<float>();
                if (j.contains("maxStepHeight")) c.maxStepHeight = j["maxStepHeight"].get<float>();
                if (j.contains("stickToFloorStepDown")) c.stickToFloorStepDown = j["stickToFloorStepDown"].get<float>();
                if (j.contains("maxSlopeAngle")) c.maxSlopeAngle = j["maxSlopeAngle"].get<float>();
                if (j.contains("mass")) c.mass = j["mass"].get<float>();
                if (j.contains("friction")) c.friction = j["friction"].get<float>();
                if (j.contains("gravityFactor")) c.gravityFactor = j["gravityFactor"].get<float>();
                if (j.contains("layer")) c.layer = j["layer"].get<uint32_t>();
                if (j.contains("coyoteTime")) c.coyoteTime = std::max(0.0f, j["coyoteTime"].get<float>());
                if (j.contains("jumpBufferTime")) c.jumpBufferTime = std::max(0.0f, j["jumpBufferTime"].get<float>());
                if (j.contains("airControlFactor")) c.airControlFactor = glm::clamp(j["airControlFactor"].get<float>(), 0.0f, 1.0f);
                if (j.contains("slopeSlideSpeed")) c.slopeSlideSpeed = std::max(0.0f, j["slopeSlideSpeed"].get<float>());
                if (j.contains("inheritMovingPlatformRotation")) c.inheritMovingPlatformRotation = j["inheritMovingPlatformRotation"].get<bool>();
                if (j.contains("rootMotionMode")) c.rootMotionMode = static_cast<ignite::CharacterRootMotionMode>(std::clamp(j["rootMotionMode"].get<int>(), 0, 2));
                if (j.contains("editBounds")) c.editBounds = j["editBounds"].get<bool>();
                c.dirty = true;
            }
            break;
        case ignite::CompType_PhysicsJoint:
            if (e.HasComponent<ignite::PhysicsJointComponent>())
            {
                auto &c = e.GetComponent<ignite::PhysicsJointComponent>();
                if (j.contains("connectedEntity")) c.connectedEntity = ignite::UUID(j["connectedEntity"].get<uint64_t>());
                if (j.contains("type")) c.desc.type = static_cast<ignite::physics::JointType>(std::clamp(j["type"].get<int>(), 0, 7));
                if (j.contains("enabled")) c.desc.enabled = j["enabled"].get<bool>();
                if (j.contains("autoConfigureConnected")) c.desc.autoConfigureConnected = j["autoConfigureConnected"].get<bool>();
                ReadVec3(j, "localAnchorA", c.desc.localAnchorA);
                ReadVec3(j, "localAnchorB", c.desc.localAnchorB);
                if (j.contains("breakForce")) c.desc.breakForce = j["breakForce"].get<float>();
                if (j.contains("breakTorque")) c.desc.breakTorque = j["breakTorque"].get<float>();
                if (j.contains("enableLimits")) c.desc.enableLimits = j["enableLimits"].get<bool>();
                if (j.contains("limitsMin")) c.desc.limitsMin = j["limitsMin"].get<float>();
                if (j.contains("limitsMax")) c.desc.limitsMax = j["limitsMax"].get<float>();
                if (j.contains("enableSpring")) c.desc.enableSpring = j["enableSpring"].get<bool>();
                if (j.contains("springFrequency")) c.desc.springFrequency = j["springFrequency"].get<float>();
                if (j.contains("springDamping")) c.desc.springDamping = j["springDamping"].get<float>();
            }
            break;
        case ignite::CompType_Vehicle:
            if (e.HasComponent<ignite::VehicleComponent>())
            {
                auto &c = e.GetComponent<ignite::VehicleComponent>();
                if (j.contains("enabled")) c.enabled = j["enabled"].get<bool>();
                ReadVec3(j, "up", c.desc.up);
                ReadVec3(j, "forward", c.desc.forward);
                if (j.contains("maxPitchRollAngle")) c.desc.maxPitchRollAngle = std::clamp(j["maxPitchRollAngle"].get<float>(), 5.0f, 89.0f);
                if (j.contains("maxEngineTorque")) c.desc.maxEngineTorque = std::max(0.0f, j["maxEngineTorque"].get<float>());
                if (j.contains("minRPM")) c.desc.minRPM = std::max(100.0f, j["minRPM"].get<float>());
                if (j.contains("maxRPM")) c.desc.maxRPM = std::max(c.desc.minRPM + 100.0f, j["maxRPM"].get<float>());
                if (j.contains("differentialRatio")) c.desc.differentialRatio = std::clamp(j["differentialRatio"].get<float>(), 0.1f, 20.0f);
                if (j.contains("wheels") && j["wheels"].is_array())
                {
                    c.desc.wheels.clear();
                    for (const auto &wj : j["wheels"])
                    {
                        ignite::physics::WheelDesc w;
                        ReadVec3(wj, "attachmentPoint", w.attachmentPoint);
                        if (wj.contains("suspensionMinLength")) w.suspensionMinLength = wj["suspensionMinLength"].get<float>();
                        if (wj.contains("suspensionMaxLength")) w.suspensionMaxLength = std::max(w.suspensionMinLength, wj["suspensionMaxLength"].get<float>());
                        if (wj.contains("suspensionFrequency")) w.suspensionFrequency = std::max(0.1f, wj["suspensionFrequency"].get<float>());
                        if (wj.contains("suspensionDamping")) w.suspensionDamping = std::max(0.0f, wj["suspensionDamping"].get<float>());
                        if (wj.contains("radius")) w.radius = std::max(0.05f, wj["radius"].get<float>());
                        if (wj.contains("width")) w.width = std::max(0.02f, wj["width"].get<float>());
                        if (wj.contains("maxSteerAngle")) w.maxSteerAngle = std::clamp(wj["maxSteerAngle"].get<float>(), 0.0f, 75.0f);
                        if (wj.contains("maxBrakeTorque")) w.maxBrakeTorque = std::max(0.0f, wj["maxBrakeTorque"].get<float>());
                        if (wj.contains("maxHandBrakeTorque")) w.maxHandBrakeTorque = std::max(0.0f, wj["maxHandBrakeTorque"].get<float>());
                        if (wj.contains("driven")) w.driven = wj["driven"].get<bool>();
                        c.desc.wheels.push_back(w);
                    }
                }
            }
            break;
        case ignite::CompType_Ragdoll:
            if (e.HasComponent<ignite::RagdollComponent>())
            {
                auto &c = e.GetComponent<ignite::RagdollComponent>();
                if (j.contains("active")) c.active = j["active"].get<bool>();
                if (j.contains("totalMass")) c.totalMass = std::max(0.5f, j["totalMass"].get<float>());
                if (j.contains("blendWeight")) c.blendWeight = std::clamp(j["blendWeight"].get<float>(), 0.0f, 1.0f);
                if (j.contains("physicsLayer")) c.physicsLayer = j["physicsLayer"].get<uint32_t>();
                if (j.contains("boneConfigs") && j["boneConfigs"].is_array())
                {
                    c.boneConfigs.clear();
                    for (const auto &bj : j["boneConfigs"])
                    {
                        ignite::RagdollBoneConfig bc;
                        if (bj.contains("jointIndex")) bc.jointIndex = bj["jointIndex"].get<int32_t>();
                        if (bj.contains("jointName")) bc.jointName = bj["jointName"].get<std::string>();
                        ReadVec3(bj, "halfExtents", bc.halfExtents);
                        ReadVec3(bj, "colliderOffset", bc.colliderOffset);
                        if (bj.contains("useCapsule")) bc.useCapsule = bj["useCapsule"].get<bool>();
                        if (bj.contains("capsuleRadius")) bc.capsuleRadius = std::max(0.01f, bj["capsuleRadius"].get<float>());
                        if (bj.contains("capsuleHalfHeight")) bc.capsuleHalfHeight = std::max(0.01f, bj["capsuleHalfHeight"].get<float>());
                        if (bj.contains("mass")) bc.mass = std::max(0.05f, bj["mass"].get<float>());
                        if (bj.contains("swingConeDeg")) bc.swingConeDeg = std::clamp(bj["swingConeDeg"].get<float>(), 0.0f, 180.0f);
                        if (bj.contains("twistMinDeg")) bc.twistMinDeg = std::clamp(bj["twistMinDeg"].get<float>(), -180.0f, 180.0f);
                        if (bj.contains("twistMaxDeg")) bc.twistMaxDeg = std::clamp(bj["twistMaxDeg"].get<float>(), -180.0f, 180.0f);
                        if (bj.contains("jointFriction")) bc.jointFriction = std::max(0.0f, bj["jointFriction"].get<float>());
                        c.boneConfigs.push_back(std::move(bc));
                    }
                }
            }
            break;
        case ignite::CompType_Rigidbody2D:
            if (e.HasComponent<ignite::Rigidbody2DComponent>())
            {
                auto &c = e.GetComponent<ignite::Rigidbody2DComponent>();
                if (j.contains("bodyType")) c.bodyType = static_cast<ignite::physics::BodyType>(std::clamp(j["bodyType"].get<int>(), 0, 2));
                if (j.contains("gravityScale")) c.gravityScale = j["gravityScale"].get<float>();
                if (j.contains("linearDamping")) c.linearDamping = j["linearDamping"].get<float>();
                if (j.contains("angularDamping")) c.angularDamping = j["angularDamping"].get<float>();
                if (j.contains("fixedRotation")) c.fixedRotation = j["fixedRotation"].get<bool>();
                if (j.contains("isAwake")) c.isAwake = j["isAwake"].get<bool>();
                if (j.contains("isEnabled")) c.isEnabled = j["isEnabled"].get<bool>();
                if (j.contains("enableSleeping")) c.enableSleeping = j["enableSleeping"].get<bool>();
            }
            break;
        case ignite::CompType_BoxCollider2D:
            if (e.HasComponent<ignite::BoxCollider2DComponent>())
            {
                auto &c = e.GetComponent<ignite::BoxCollider2DComponent>();
                ReadVec2(j, "offset", c.offset);
                ReadVec2(j, "size", c.size);
                if (j.contains("density")) c.density = j["density"].get<float>();
                if (j.contains("friction")) c.friction = j["friction"].get<float>();
                if (j.contains("restitution")) c.restitution = j["restitution"].get<float>();
                if (j.contains("isSensor")) c.isSensor = j["isSensor"].get<bool>();
                if (j.contains("editBounds")) c.editBounds = j["editBounds"].get<bool>();
                c.dirty = true;
            }
            break;
        case ignite::CompType_CircleCollider2D:
            if (e.HasComponent<ignite::CircleCollider2DComponent>())
            {
                auto &c = e.GetComponent<ignite::CircleCollider2DComponent>();
                ReadVec2(j, "center", c.center);
                if (j.contains("radius")) c.radius = j["radius"].get<float>();
                if (j.contains("density")) c.density = j["density"].get<float>();
                if (j.contains("friction")) c.friction = j["friction"].get<float>();
                if (j.contains("restitution")) c.restitution = j["restitution"].get<float>();
                if (j.contains("isSensor")) c.isSensor = j["isSensor"].get<bool>();
                if (j.contains("editBounds")) c.editBounds = j["editBounds"].get<bool>();
                c.dirty = true;
            }
            break;
        case ignite::CompType_Animator2D:
            if (e.HasComponent<ignite::Animator2DComponent>() && j.contains("controllerHandle"))
                e.GetComponent<ignite::Animator2DComponent>().controllerHandle = ignite::AssetHandle(j["controllerHandle"].get<uint64_t>());
            break;
        case ignite::CompType_AudioSource:
            if (e.HasComponent<ignite::AudioSourceComponent>())
            {
                auto &c = e.GetComponent<ignite::AudioSourceComponent>();
                if (j.contains("handle")) c.handle = ignite::AssetHandle(j["handle"].get<uint64_t>());
                if (j.contains("volume")) c.volume = j["volume"].get<float>();
                if (j.contains("pitch")) c.pitch = j["pitch"].get<float>();
                if (j.contains("pan")) c.pan = j["pan"].get<float>();
                if (j.contains("playOnStart")) c.playOnStart = j["playOnStart"].get<bool>();
                if (j.contains("loop")) c.loop = j["loop"].get<bool>();
                if (j.contains("spatial")) c.spatial = j["spatial"].get<bool>();
                if (j.contains("minDistance")) c.minDistance = j["minDistance"].get<float>();
                if (j.contains("maxDistance")) c.maxDistance = j["maxDistance"].get<float>();
                if (j.contains("rolloffMode")) c.rolloffMode = static_cast<ignite::AudioSourceComponent::AudioRolloffMode>(std::clamp(j["rolloffMode"].get<int>(), 0, 3));
                if (j.contains("mixerBus")) c.mixerBus = j["mixerBus"].get<std::string>();
                if (j.contains("enableOcclusion")) c.enableOcclusion = j["enableOcclusion"].get<bool>();
                if (j.contains("occlusionStrength")) c.occlusionStrength = j["occlusionStrength"].get<float>();
                if (j.contains("occlusionSmoothSpeed")) c.occlusionSmoothSpeed = std::max(0.0f, j["occlusionSmoothSpeed"].get<float>());
            }
            break;
        case ignite::CompType_AudioListener:
            if (e.HasComponent<ignite::AudioListenerComponent>())
            {
                auto &c = e.GetComponent<ignite::AudioListenerComponent>();
                if (j.contains("enabled")) c.enabled = j["enabled"].get<bool>();
                if (j.contains("primary")) c.primary = j["primary"].get<bool>();
                if (j.contains("dopplerScale")) c.dopplerScale = j["dopplerScale"].get<float>();
                if (j.contains("distanceFactor")) c.distanceFactor = j["distanceFactor"].get<float>();
                if (j.contains("rolloffScale")) c.rolloffScale = j["rolloffScale"].get<float>();
            }
            break;
        case ignite::CompType_Prefab:
            if (e.HasComponent<ignite::PrefabComponent>())
            {
                auto &c = e.GetComponent<ignite::PrefabComponent>();
                if (j.contains("prefabHandle")) c.prefabHandle = ignite::AssetHandle(j["prefabHandle"].get<uint64_t>());
                if (j.contains("isRoot")) c.isRoot = j["isRoot"].get<bool>();
            }
            break;
        case ignite::CompType_Script:
            if (e.HasComponent<ignite::ScriptComponent>())
            {
                auto &c = e.GetComponent<ignite::ScriptComponent>();
                const bool hasHandle = j.contains("scriptHandle");
                const bool hasClassName = j.contains("className");
                if (hasHandle)
                {
                    c.scriptHandle = ignite::AssetHandle(j["scriptHandle"].get<uint64_t>());
                    if (c.scriptHandle == ignite::AssetHandle(0))
                    {
                        if (!hasClassName)
                            c.className = "EMPTY";
                    }
                    else if (!hasClassName)
                    {
                        const std::string resolved = ignite::ScriptEngine::ResolveClassNameFromScriptAsset(c.scriptHandle);
                        c.className = resolved.empty() ? "EMPTY" : resolved;
                    }
                }
                if (hasClassName)
                {
                    c.className = j["className"].get<std::string>();
                    if (!hasHandle)
                    {
                        c.scriptHandle = ignite::ScriptEngine::FindScriptAssetHandleForClass(c.className);
                    }
                }
                if (j.contains("fields") && j["fields"].is_object())
                {
                    if (ignite::ScriptEngine *se = ignite::ScriptEngine::GetInstance(); se && se->IsEntityClassExists(c.className))
                    {
                        if (Ref<ignite::ScriptClass> sc = se->GetEntityClassByName(c.className))
                        {
                            auto &defsMap = sc->GetFields();
                            auto *instMapPtr = sc->GetInstanceFieldsById(e.GetUUID());
                            std::unordered_map<std::string, ignite::ScriptInstanceField> updated =
                                instMapPtr ? *instMapPtr : sc->GetDefaultFields();
                            for (const auto &[fn, fval] : j["fields"].items())
                            {
                                auto dit = defsMap.find(fn);
                                if (dit == defsMap.end())
                                    continue;
                                ignite::ScriptInstanceField &slot = updated[fn];
                                slot.field = dit->second;
                                switch (dit->second.Type)
                                {
                                case ignite::ScriptFieldType::Bool:    slot.SetValue<bool>(fval.get<bool>()); break;
                                case ignite::ScriptFieldType::Byte:    slot.SetValue<uint8_t>(static_cast<uint8_t>(fval.get<int>())); break;
                                case ignite::ScriptFieldType::SByte:   slot.SetValue<int8_t>(static_cast<int8_t>(fval.get<int>())); break;
                                case ignite::ScriptFieldType::Short:   slot.SetValue<int16_t>(static_cast<int16_t>(fval.get<int>())); break;
                                case ignite::ScriptFieldType::UShort:  slot.SetValue<uint16_t>(static_cast<uint16_t>(fval.get<int>())); break;
                                case ignite::ScriptFieldType::Int:
                                case ignite::ScriptFieldType::Enum:    slot.SetValue<int32_t>(fval.get<int32_t>()); break;
                                case ignite::ScriptFieldType::UInt:    slot.SetValue<uint32_t>(fval.get<uint32_t>()); break;
                                case ignite::ScriptFieldType::Long:    slot.SetValue<int64_t>(fval.get<int64_t>()); break;
                                case ignite::ScriptFieldType::ULong:
                                case ignite::ScriptFieldType::Entity:
                                case ignite::ScriptFieldType::Asset:   slot.SetValue<uint64_t>(fval.get<uint64_t>()); break;
                                case ignite::ScriptFieldType::Float:   slot.SetValue<float>(fval.get<float>()); break;
                                case ignite::ScriptFieldType::Double:  slot.SetValue<double>(fval.get<double>()); break;
                                case ignite::ScriptFieldType::String:  slot.SetValue<std::string>(fval.get<std::string>()); break;
                                case ignite::ScriptFieldType::Vector2:
                                    if (fval.is_array() && fval.size() >= 2)
                                        slot.SetValue<glm::vec2>({ fval[0].get<float>(), fval[1].get<float>() });
                                    break;
                                case ignite::ScriptFieldType::Vector3:
                                    if (fval.is_array() && fval.size() >= 3)
                                        slot.SetValue<glm::vec3>({ fval[0].get<float>(), fval[1].get<float>(), fval[2].get<float>() });
                                    break;
                                case ignite::ScriptFieldType::Vector4:
                                case ignite::ScriptFieldType::Color:
                                    if (fval.is_array() && fval.size() >= 4)
                                        slot.SetValue<glm::vec4>({ fval[0].get<float>(), fval[1].get<float>(), fval[2].get<float>(), fval[3].get<float>() });
                                    break;
                                default: break;
                                }
                            }
                            sc->InsertInstanceFields(e.GetUUID(), updated);
                        }
                    }
                }
            }
            break;
        case ignite::CompType_LuaScript:
            if (e.HasComponent<ignite::LuaScriptComponent>())
            {
                auto &c = e.GetComponent<ignite::LuaScriptComponent>();
                if (j.contains("scriptHandle"))
                {
                    c.scriptHandle = ignite::AssetHandle(j["scriptHandle"].get<uint64_t>());
                    if (c.scriptHandle == ignite::AssetHandle(0))
                    {
                        c.scriptPath.clear();
                    }
                    else if (auto *am = ignite::AssetManager::GetInstance())
                    {
                        const auto &meta = am->GetMetaData(c.scriptHandle);
                        c.scriptPath = meta.filepath;
                    }
                }
                if (j.contains("scriptPath") && j["scriptPath"].is_string())
                {
                    c.scriptPath = j["scriptPath"].get<std::string>();
                }
                if (j.contains("fields") && j["fields"].is_object())
                {
                    std::unordered_map<std::string, ignite::LuaFieldDesc> defsByName;
                    std::filesystem::path absPath = c.scriptPath;
                    if (!absPath.empty() && !absPath.is_absolute())
                    {
                        if (Ref<ignite::Project> proj = ignite::Project::GetActive())
                        {
                            auto pAsset = proj->GetAssetDirectory() / absPath;
                            auto pProj = proj->GetDirectory() / absPath;
                            if (std::filesystem::exists(pAsset)) absPath = pAsset;
                            else if (std::filesystem::exists(pProj)) absPath = pProj;
                        }
                    }
                    if (!absPath.empty() && std::filesystem::exists(absPath))
                    {
                        for (auto &d : ignite::lua::Script::GetOrInspectFields(absPath))
                            defsByName[d.name] = d;
                    }

                    for (const auto &[fn, fval] : j["fields"].items())
                    {
                        ignite::ScriptFieldType ftype = ignite::ScriptFieldType::Invalid;
                        auto dit = defsByName.find(fn);
                        if (dit != defsByName.end())
                            ftype = dit->second.type;
                        else if (auto eit = c.fields.find(fn); eit != c.fields.end())
                            ftype = eit->second.type;
                        else if (fval.is_boolean()) ftype = ignite::ScriptFieldType::Bool;
                        else if (fval.is_number_integer()) ftype = ignite::ScriptFieldType::Int;
                        else if (fval.is_number_float()) ftype = ignite::ScriptFieldType::Float;
                        else if (fval.is_string()) ftype = ignite::ScriptFieldType::String;

                        ignite::LuaFieldValue val;
                        switch (ftype)
                        {
                        case ignite::ScriptFieldType::Bool:   val = fval.get<bool>(); break;
                        case ignite::ScriptFieldType::Int:    val = fval.get<int32_t>(); break;
                        case ignite::ScriptFieldType::Float:  val = fval.get<float>(); break;
                        case ignite::ScriptFieldType::String: val = fval.get<std::string>(); break;
                        case ignite::ScriptFieldType::Vector2:
                            if (fval.is_array() && fval.size() >= 2)
                                val = glm::vec2(fval[0].get<float>(), fval[1].get<float>());
                            break;
                        case ignite::ScriptFieldType::Vector3:
                            if (fval.is_array() && fval.size() >= 3)
                                val = glm::vec3(fval[0].get<float>(), fval[1].get<float>(), fval[2].get<float>());
                            break;
                        case ignite::ScriptFieldType::Vector4:
                        case ignite::ScriptFieldType::Color:
                            if (fval.is_array() && fval.size() >= 4)
                                val = glm::vec4(fval[0].get<float>(), fval[1].get<float>(), fval[2].get<float>(), fval[3].get<float>());
                            break;
                        case ignite::ScriptFieldType::Entity:
                        case ignite::ScriptFieldType::Asset:
                            val = fval.get<uint64_t>();
                            break;
                        case ignite::ScriptFieldType::Enum:
                            if (fval.is_string()) val = fval.get<std::string>();
                            else val = fval.get<int32_t>();
                            break;
                        default: break;
                        }
                        if (dit != defsByName.end())
                            val = ignite::ClampLuaFieldValue(dit->second, val);
                        if (ignite::IsLuaFieldValueCompatible(ftype, val))
                        {
                            c.fields[fn] = ignite::LuaSerializedField{ ftype, std::move(val) };
                        }
                    }
                }
            }
            break;
        case ignite::CompType_Terrain:
            if (e.HasComponent<ignite::TerrainComponent>())
            {
                auto &c = e.GetComponent<ignite::TerrainComponent>();
                if (j.contains("resolution")) c.resolution = j["resolution"].get<uint32_t>();
                if (j.contains("worldSize")) c.worldSize = j["worldSize"].get<float>();
                if (j.contains("maxHeight")) c.maxHeight = j["maxHeight"].get<float>();
                if (j.contains("noiseFrequency")) c.noiseFrequency = j["noiseFrequency"].get<float>();
                if (j.contains("noiseSeed")) c.noiseSeed = j["noiseSeed"].get<int>();
                if (j.contains("lodLevels")) c.lodLevels = j["lodLevels"].get<uint32_t>();
                if (j.contains("lodMaxPixelError")) c.lodMaxPixelError = j["lodMaxPixelError"].get<float>();
                if (j.contains("lodBias")) c.lodBias = j["lodBias"].get<float>();
                if (j.contains("enableFrustumCulling")) c.enableFrustumCulling = j["enableFrustumCulling"].get<bool>();
                if (j.contains("enableHiZCulling")) c.enableHiZCulling = j["enableHiZCulling"].get<bool>();
                if (j.contains("foliageEnabled")) c.foliageEnabled = j["foliageEnabled"].get<bool>();
                if (j.contains("heightmapHandle")) c.heightmapHandle = ignite::AssetHandle(j["heightmapHandle"].get<uint64_t>());
                if (j.contains("materialHandle")) c.materialHandle = ignite::AssetHandle(j["materialHandle"].get<uint64_t>());
            }
            break;
        case ignite::CompType_ParticleSystem:
            if (e.HasComponent<ignite::ParticleSystemComponent>())
            {
                auto &c = e.GetComponent<ignite::ParticleSystemComponent>();
                if (j.contains("isPlaying")) c.isPlaying = j["isPlaying"].get<bool>();
                if (j.contains("type")) c.settings.type = static_cast<ignite::ParticleEmitterType>(std::clamp(j["type"].get<int>(), 0, 4));
                if (j.contains("blendMode")) c.settings.blendMode = static_cast<ignite::ParticleBlendMode>(std::clamp(j["blendMode"].get<int>(), 0, 1));
                if (j.contains("maxParticles")) c.settings.maxParticles = std::clamp(j["maxParticles"].get<uint32_t>(), 10u, 100000u);
                if (j.contains("emissionRate")) c.settings.emissionRate = j["emissionRate"].get<float>();
                if (j.contains("lifetimeMin")) c.settings.lifetimeMin = j["lifetimeMin"].get<float>();
                if (j.contains("lifetimeMax")) c.settings.lifetimeMax = j["lifetimeMax"].get<float>();
                if (j.contains("drag")) c.settings.drag = j["drag"].get<float>();
                if (j.contains("spawnRadius")) c.settings.spawnRadius = j["spawnRadius"].get<float>();
                ReadVec4(j, "startColor", c.settings.startColor);
                ReadVec4(j, "endColor", c.settings.endColor);
                ReadVec2(j, "startSize", c.settings.startSize);
                ReadVec2(j, "endSize", c.settings.endSize);
                ReadVec3(j, "acceleration", c.settings.acceleration);
                if (j.contains("textureHandle")) c.settings.textureHandle = ignite::AssetHandle(j["textureHandle"].get<uint64_t>());
            }
            break;
        case ignite::CompType_NetworkIdentity:
            if (e.HasComponent<ignite::NetworkIdentityComponent>())
            {
                auto &c = e.GetComponent<ignite::NetworkIdentityComponent>();
                if (j.contains("isLocalPlayer")) c.isLocalPlayer = j["isLocalPlayer"].get<bool>();
                if (j.contains("replicate")) c.replicate = j["replicate"].get<bool>();
                if (j.contains("prefab")) c.prefab = j["prefab"].get<std::string>();
            }
            break;
        case ignite::CompType_NavMesh:
            if (e.HasComponent<ignite::NavMeshComponent>())
            {
                auto &c = e.GetComponent<ignite::NavMeshComponent>();
                if (j.contains("drawDebug")) c.drawDebug = j["drawDebug"].get<bool>();
                if (j.contains("autoBakeOnStart")) c.autoBakeOnStart = j["autoBakeOnStart"].get<bool>();
                if (j.contains("cellSize")) c.settings.cellSize = j["cellSize"].get<float>();
                if (j.contains("agentRadius")) c.settings.agentRadius = j["agentRadius"].get<float>();
                if (j.contains("agentHeight")) c.settings.agentHeight = j["agentHeight"].get<float>();
                if (j.contains("maxSlopeDegrees")) c.settings.maxSlopeDegrees = j["maxSlopeDegrees"].get<float>();
                if (j.contains("maxStepHeight")) c.settings.maxStepHeight = j["maxStepHeight"].get<float>();
                if (j.contains("layerMask")) c.settings.layerMask = j["layerMask"].get<uint32_t>();
                if (j.contains("staticOnly")) c.settings.staticOnly = j["staticOnly"].get<bool>();
                if (j.contains("skipSensors")) c.settings.skipSensors = j["skipSensors"].get<bool>();
                if (j.contains("includeWithoutRigidbody")) c.settings.includeWithoutRigidbody = j["includeWithoutRigidbody"].get<bool>();
                ReadVec3(j, "boundsMin", c.settings.boundsMin);
                ReadVec3(j, "boundsMax", c.settings.boundsMax);
            }
            break;
        case ignite::CompType_NavAgent:
            if (e.HasComponent<ignite::NavAgentComponent>())
            {
                auto &c = e.GetComponent<ignite::NavAgentComponent>();
                if (j.contains("radius")) c.radius = j["radius"].get<float>();
                if (j.contains("height")) c.height = j["height"].get<float>();
                if (j.contains("maxSpeed")) c.maxSpeed = j["maxSpeed"].get<float>();
                if (j.contains("acceleration")) c.acceleration = j["acceleration"].get<float>();
                if (j.contains("stoppingDistance")) c.stoppingDistance = j["stoppingDistance"].get<float>();
                if (j.contains("avoidanceWeight")) c.avoidanceWeight = j["avoidanceWeight"].get<float>();
                if (j.contains("autoRotate")) c.autoRotate = j["autoRotate"].get<bool>();
                if (j.contains("useRootMotion")) c.useRootMotion = j["useRootMotion"].get<bool>();
                if (j.contains("angularSpeed")) c.angularSpeed = j["angularSpeed"].get<float>();
                if (j.contains("drawDebug")) c.drawDebug = j["drawDebug"].get<bool>();
            }
            break;
        case ignite::CompType_BehaviorTree:
            if (e.HasComponent<ignite::BehaviorTreeComponent>())
            {
                auto &c = e.GetComponent<ignite::BehaviorTreeComponent>();
                if (j.contains("enabled")) c.enabled = j["enabled"].get<bool>();
                if (j.contains("autoUpdatePerception")) c.autoUpdatePerception = j["autoUpdatePerception"].get<bool>();
                if (j.contains("tickInterval")) c.tickInterval = j["tickInterval"].get<float>();
                if (j.contains("treeName")) c.treeName = j["treeName"].get<std::string>();
                if (j.contains("perceptionTargetUUID")) c.perceptionTargetUUID = ignite::UUID(j["perceptionTargetUUID"].get<uint64_t>());
                if (j.contains("sightRange")) c.perception.config.sightRange = j["sightRange"].get<float>();
                if (j.contains("sightHalfAngleDeg")) c.perception.config.sightHalfAngleDeg = j["sightHalfAngleDeg"].get<float>();
                if (j.contains("eyeHeight")) c.perception.config.eyeHeight = j["eyeHeight"].get<float>();
                if (j.contains("targetHeightOffset")) c.perception.config.targetHeightOffset = j["targetHeightOffset"].get<float>();
                if (j.contains("hearingRange")) c.perception.config.hearingRange = j["hearingRange"].get<float>();
                if (j.contains("alertDecaySeconds")) c.perception.config.alertDecaySeconds = j["alertDecaySeconds"].get<float>();
                if (j.contains("soundDecaySeconds")) c.perception.config.soundDecaySeconds = j["soundDecaySeconds"].get<float>();
            }
            break;
        case ignite::CompType_Decal:
            if (e.HasComponent<ignite::DecalComponent>())
            {
                auto &c = e.GetComponent<ignite::DecalComponent>();
                if (j.contains("albedoTexture")) c.albedoTexture = ignite::AssetHandle(j["albedoTexture"].get<uint64_t>());
                if (j.contains("normalTexture")) c.normalTexture = ignite::AssetHandle(j["normalTexture"].get<uint64_t>());
                if (j.contains("roughnessTexture")) c.roughnessTexture = ignite::AssetHandle(j["roughnessTexture"].get<uint64_t>());
                ReadVec4(j, "tint", c.tint);
                ReadVec3(j, "boxExtents", c.boxExtents);
                if (j.contains("opacity")) c.opacity = j["opacity"].get<float>();
                if (j.contains("roughnessOverride")) c.roughnessOverride = j["roughnessOverride"].get<float>();
                if (j.contains("metallicOverride")) c.metallicOverride = j["metallicOverride"].get<float>();
                if (j.contains("angleFadeThreshold")) c.angleFadeThreshold = j["angleFadeThreshold"].get<float>();
                if (j.contains("sortPriority")) c.sortPriority = j["sortPriority"].get<int32_t>();
                if (j.contains("visible")) c.visible = j["visible"].get<bool>();
                if (j.contains("lifetime")) c.lifetime = std::max(0.0f, j["lifetime"].get<float>());
                if (j.contains("fadeOutDuration")) c.fadeOutDuration = std::max(0.0f, j["fadeOutDuration"].get<float>());
            }
            break;
        case ignite::CompType_VirtualCamera:
            if (e.HasComponent<ignite::VirtualCameraComponent>())
            {
                auto &c = e.GetComponent<ignite::VirtualCameraComponent>();
                if (j.contains("priority")) c.priority = j["priority"].get<int32_t>();
                if (j.contains("active")) c.active = j["active"].get<bool>();
                if (j.contains("mode")) c.mode = static_cast<ignite::VirtualCameraMode>(std::clamp(j["mode"].get<int>(), 0, 4));
                if (j.contains("fov")) c.fov = std::clamp(j["fov"].get<float>(), 10.0f, 150.0f);
                if (j.contains("nearClip")) c.nearClip = std::max(0.01f, j["nearClip"].get<float>());
                if (j.contains("farClip")) c.farClip = std::max(c.nearClip + 1.0f, j["farClip"].get<float>());
                if (j.contains("blendDuration")) c.blendDuration = std::max(0.0f, j["blendDuration"].get<float>());
                if (j.contains("blendCurve")) c.blendCurve = static_cast<ignite::CameraBlendCurve>(std::clamp(j["blendCurve"].get<int>(), 0, 3));
                if (j.contains("followTargetUUID")) c.followTargetUUID = ignite::UUID(j["followTargetUUID"].get<uint64_t>());
                if (j.contains("lookAtTargetUUID")) c.lookAtTargetUUID = ignite::UUID(j["lookAtTargetUUID"].get<uint64_t>());
                ReadVec3(j, "followOffset", c.followOffset);
                if (j.contains("damping")) c.damping = std::max(0.0f, j["damping"].get<float>());
                if (j.contains("dynamicFovOffset")) c.dynamicFovOffset = j["dynamicFovOffset"].get<float>();
                if (j.contains("yaw")) c.yaw = j["yaw"].get<float>();
                if (j.contains("pitch")) c.pitch = glm::clamp(j["pitch"].get<float>(), -85.0f, 85.0f);
            }
            break;
        case ignite::CompType_SpringArm:
            if (e.HasComponent<ignite::SpringArmComponent>())
            {
                auto &c = e.GetComponent<ignite::SpringArmComponent>();
                if (j.contains("targetArmLength")) c.targetArmLength = std::max(0.1f, j["targetArmLength"].get<float>());
                if (j.contains("probeRadius")) c.probeRadius = std::max(0.01f, j["probeRadius"].get<float>());
                if (j.contains("collisionLayerMask")) c.collisionLayerMask = j["collisionLayerMask"].get<uint32_t>();
                if (j.contains("pullInSpeed")) c.pullInSpeed = std::max(0.1f, j["pullInSpeed"].get<float>());
                if (j.contains("easeOutSpeed")) c.easeOutSpeed = std::max(0.1f, j["easeOutSpeed"].get<float>());
                if (j.contains("minDitherDistance")) c.minDitherDistance = std::max(0.0f, j["minDitherDistance"].get<float>());
                ReadVec3(j, "socketOffset", c.socketOffset);
            }
            break;
        case ignite::CompType_TimeDilation:
            if (e.HasComponent<ignite::TimeDilationComponent>())
            {
                auto &c = e.GetComponent<ignite::TimeDilationComponent>();
                if (j.contains("localTimeScale")) c.localTimeScale = std::clamp(j["localTimeScale"].get<float>(), 0.0f, 4.0f);
                if (j.contains("group")) c.group = static_cast<ignite::TimeGroup>(std::clamp(j["group"].get<int>(), 0, 5));
            }
            break;
        case ignite::CompType_GameplayTag:
            if (e.HasComponent<ignite::GameplayTagComponent>() && j.contains("tagsCsv"))
            {
                auto &c = e.GetComponent<ignite::GameplayTagComponent>();
                c.ClearTags();
                const std::string csv = j["tagsCsv"].get<std::string>();
                size_t start = 0;
                while (start < csv.size())
                {
                    const size_t comma = csv.find(',', start);
                    const std::string tok = (comma == std::string::npos) ? csv.substr(start) : csv.substr(start, comma - start);
                    if (!tok.empty()) c.AddTag(tok);
                    if (comma == std::string::npos) break;
                    start = comma + 1;
                }
            }
            break;
        case ignite::CompType_VfxEffect:
            if (e.HasComponent<ignite::VfxEffectComponent>())
            {
                auto &c = e.GetComponent<ignite::VfxEffectComponent>();
                if (j.contains("effectHandle")) c.effectHandle = ignite::AssetHandle(j["effectHandle"].get<uint64_t>());
                if (j.contains("playOnStart")) c.playOnStart = j["playOnStart"].get<bool>();
                if (j.contains("loop")) c.loop = j["loop"].get<bool>();
                if (j.contains("speed")) c.speed = std::max(0.0f, j["speed"].get<float>());
                if (j.contains("scale")) c.scale = std::max(0.01f, j["scale"].get<float>());
                ReadVec4(j, "tint", c.tint);
                ReadVec4(j, "dynamicInput", c.dynamicInput);
                if (j.contains("autoDestroy")) c.autoDestroy = j["autoDestroy"].get<bool>();
            }
            break;
        case ignite::CompType_TrailRenderer:
            if (e.HasComponent<ignite::TrailRendererComponent>())
            {
                auto &c = e.GetComponent<ignite::TrailRendererComponent>();
                if (j.contains("emitting")) c.emitting = j["emitting"].get<bool>();
                if (j.contains("lifetime")) c.lifetime = std::max(0.01f, j["lifetime"].get<float>());
                if (j.contains("minVertexDistance")) c.minVertexDistance = std::max(0.001f, j["minVertexDistance"].get<float>());
                if (j.contains("startWidth")) c.startWidth = std::max(0.0f, j["startWidth"].get<float>());
                if (j.contains("endWidth")) c.endWidth = std::max(0.0f, j["endWidth"].get<float>());
                ReadVec4(j, "startColor", c.startColor);
                ReadVec4(j, "endColor", c.endColor);
                if (j.contains("textureHandle")) c.textureHandle = ignite::AssetHandle(j["textureHandle"].get<uint64_t>());
                if (j.contains("socketName")) c.socketName = j["socketName"].get<std::string>();
                ReadVec3(j, "offset", c.offset);
                if (j.contains("maxPoints")) c.maxPoints = std::clamp(j["maxPoints"].get<uint32_t>(), 2u, 256u);
                if (j.contains("additive")) c.additive = j["additive"].get<bool>();
            }
            break;
        case ignite::CompType_AudioReverbZone:
            if (e.HasComponent<ignite::AudioReverbZoneComponent>())
            {
                auto &c = e.GetComponent<ignite::AudioReverbZoneComponent>();
                if (j.contains("enabled")) c.enabled = j["enabled"].get<bool>();
                if (j.contains("minDistance")) c.minDistance = std::max(0.0f, j["minDistance"].get<float>());
                if (j.contains("maxDistance")) c.maxDistance = std::max(c.minDistance + 0.1f, j["maxDistance"].get<float>());
                if (j.contains("decayTime")) c.decayTime = j["decayTime"].get<float>();
                if (j.contains("earlyDelay")) c.earlyDelay = j["earlyDelay"].get<float>();
                if (j.contains("lateDelay")) c.lateDelay = j["lateDelay"].get<float>();
                if (j.contains("highCut")) c.highCut = j["highCut"].get<float>();
                if (j.contains("diffusion")) c.diffusion = j["diffusion"].get<float>();
                if (j.contains("density")) c.density = j["density"].get<float>();
                if (j.contains("wetLevel")) c.wetLevel = j["wetLevel"].get<float>();
                if (j.contains("dryLevel")) c.dryLevel = j["dryLevel"].get<float>();
                if (j.contains("priority")) c.priority = j["priority"].get<int32_t>();
            }
            break;
        case ignite::CompType_SaveableEntity:
            if (e.HasComponent<ignite::SaveableEntityComponent>())
            {
                auto &c = e.GetComponent<ignite::SaveableEntityComponent>();
                if (j.contains("saveKey")) c.saveKey = j["saveKey"].get<std::string>();
                if (j.contains("saveTransform")) c.saveTransform = j["saveTransform"].get<bool>();
                if (j.contains("saveVisibility")) c.saveVisibility = j["saveVisibility"].get<bool>();
                if (j.contains("saveTags")) c.saveTags = j["saveTags"].get<bool>();
                if (j.contains("customStateJson")) c.customStateJson = j["customStateJson"].get<std::string>();
            }
            break;
        case ignite::CompType_StreamingVolume:
            if (e.HasComponent<ignite::StreamingVolumeComponent>())
            {
                auto &c = e.GetComponent<ignite::StreamingVolumeComponent>();
                if (j.contains("targetCellId")) c.targetCellId = ignite::UUID(j["targetCellId"].get<uint64_t>());
                if (j.contains("loadOnEnter")) c.loadOnEnter = j["loadOnEnter"].get<bool>();
                if (j.contains("unloadOnExit")) c.unloadOnExit = j["unloadOnExit"].get<bool>();
                if (j.contains("triggerRadius")) c.triggerRadius = std::max(0.1f, j["triggerRadius"].get<float>());
            }
            break;
        default:
            return false;
        }

        scene->SetDirtyFlag(true);
        ignite::EditorHostLayer::BumpSceneRevision();
        return true;
    }
    catch (...)
    {
        return false;
    }
}

IGN_API bool Ignite_Component_Action(uint64_t uuid, int componentType, const char *action, const char * /*argJson*/)
{
    Ref<ignite::Scene> scene = helper::GetActiveScene();
    if (!scene || uuid == 0 || !action)
        return false;
    ignite::Entity e = ignite::SceneManager::GetEntity(scene.get(), ignite::UUID(uuid));
    if (!e.IsValid())
        return false;

    const std::string act(action);
    if (componentType == ignite::CompType_ParticleSystem && e.HasComponent<ignite::ParticleSystemComponent>())
    {
        auto &ps = e.GetComponent<ignite::ParticleSystemComponent>();
        if (act == "preset_fire") { ps.settings = ignite::ParticleEmitterSettings::CreateFire(); return true; }
        if (act == "preset_smoke") { ps.settings = ignite::ParticleEmitterSettings::CreateSmoke(); return true; }
        if (act == "play") { ps.isPlaying = true; return true; }
        if (act == "pause") { ps.isPlaying = false; return true; }
    }
    if (componentType == ignite::CompType_StaticMesh && act == "decompose")
    {
        return Ignite_Scene_ExtractMeshParts(uuid);
    }
    if (componentType == ignite::CompType_SkeletalMesh && act == "decompose")
    {
        return Ignite_Scene_ExtractMeshParts(uuid);
    }
    if (componentType == ignite::CompType_IrradianceVolume && act == "bake_gi")
    {
        return Ignite_GI_StartBake();
    }
    if (componentType == ignite::CompType_ReflectionProbe && act == "bake_probes")
    {
        return Ignite_GI_BakeReflectionProbes();
    }
    if (componentType == ignite::CompType_NavMesh && e.HasComponent<ignite::NavMeshComponent>())
    {
        auto &nm = e.GetComponent<ignite::NavMeshComponent>();
        if (act == "bake")
        {
            // Collect scene geometry on the main thread, then run Recast voxelization on AssetWorker.
            std::vector<glm::vec3> worldVerts;
            std::vector<uint32_t> worldIndices;
            const auto settings = nm.settings;

            auto terrainView = scene->registry->view<ignite::TransformComponent, ignite::TerrainComponent>();
            for (entt::entity te : terrainView)
            {
                if (const auto *rc = scene->registry->try_get<ignite::RenderingComponent>(te); rc && !rc->visible)
                    continue;
                const auto &ttr = terrainView.get<ignite::TransformComponent>(te);
                const auto &tc = terrainView.get<ignite::TerrainComponent>(te);
                if (tc.data && !tc.data->heightmap.empty())
                {
                    const uint32_t res = tc.data->resolution;
                    const glm::mat4 worldMat = ttr.world.GetMatrix();
                    const uint32_t base = static_cast<uint32_t>(worldVerts.size());
                    const uint32_t step = std::max(1u, res / 128u);
                    const uint32_t gw = (res - 1u) / step + 1u;
                    const float halfSize = tc.data->worldSize * 0.5f;
                    for (uint32_t z = 0; z < gw; ++z)
                    {
                        const uint32_t sz = std::min(z * step, res - 1u);
                        const float lz = -halfSize + (static_cast<float>(sz) / static_cast<float>(res - 1u)) * tc.data->worldSize;
                        for (uint32_t x = 0; x < gw; ++x)
                        {
                            const uint32_t sx = std::min(x * step, res - 1u);
                            const float lx = -halfSize + (static_cast<float>(sx) / static_cast<float>(res - 1u)) * tc.data->worldSize;
                            const float ly = tc.data->heightmap[static_cast<size_t>(sz) * res + sx] * tc.data->maxHeight;
                            worldVerts.push_back(glm::vec3(worldMat * glm::vec4(lx, ly, lz, 1.0f)));
                        }
                    }
                    for (uint32_t z = 0; z + 1 < gw; ++z)
                    {
                        for (uint32_t x = 0; x + 1 < gw; ++x)
                        {
                            const uint32_t i0 = base + z * gw + x;
                            const uint32_t i1 = i0 + 1;
                            const uint32_t i2 = i0 + gw;
                            const uint32_t i3 = i2 + 1;
                            worldIndices.push_back(i0); worldIndices.push_back(i2); worldIndices.push_back(i1);
                            worldIndices.push_back(i1); worldIndices.push_back(i2); worldIndices.push_back(i3);
                        }
                    }
                }
            }

            if (auto *am = ignite::AssetManager::GetInstance())
            {
                auto meshView = scene->registry->view<ignite::TransformComponent, ignite::StaticMeshComponent>();
                for (entt::entity me : meshView)
                {
                    if (const auto *rc = scene->registry->try_get<ignite::RenderingComponent>(me); rc && !rc->visible)
                        continue;
                    const auto &mtr = meshView.get<ignite::TransformComponent>(me);
                    const auto &smc = meshView.get<ignite::StaticMeshComponent>(me);
                    if (smc.handle == ignite::AssetHandle(0))
                        continue;
                    Ref<ignite::StaticMesh> sm = am->GetAsset<ignite::StaticMesh>(smc.handle);
                    if (!sm)
                        continue;
                    std::vector<glm::vec3> localV;
                    std::vector<uint32_t> localI;
                    sm->ExtractMeshData(localV, localI);
                    const uint32_t base = static_cast<uint32_t>(worldVerts.size());
                    const glm::mat4 worldMat = mtr.world.GetMatrix();
                    worldVerts.reserve(worldVerts.size() + localV.size());
                    for (const glm::vec3 &v : localV)
                        worldVerts.push_back(glm::vec3(worldMat * glm::vec4(v, 1.0f)));
                    worldIndices.reserve(worldIndices.size() + localI.size());
                    for (uint32_t idx : localI)
                        worldIndices.push_back(base + idx);
                }
            }

            const ignite::UUID targetUuid(uuid);
            ignite::AssetWorker::SubmitJob("Baking NavMesh...", [scene, targetUuid, settings,
                worldVerts = std::move(worldVerts), worldIndices = std::move(worldIndices)]()
            {
                ignite::AssetWorker::ReportStatus("Baking NavMesh...", 0.5f);
                Ref<ignite::NavMesh> built = CreateRef<ignite::NavMesh>();
                const bool ok = built->BuildFromGeometry(worldVerts, worldIndices, settings);
                ignite::Application::SubmitToMainThread([scene, targetUuid, built, ok]()
                {
                    if (ok && scene)
                    {
                        ignite::Entity target = ignite::SceneManager::GetEntity(scene.get(), targetUuid);
                        if (target.IsValid() && target.HasComponent<ignite::NavMeshComponent>())
                        {
                            target.GetComponent<ignite::NavMeshComponent>().navMesh = built;
                            scene->SetDirtyFlag(true);
                            ignite::EditorHostLayer::BumpSceneRevision();
                        }
                    }
                    ignite::AssetWorker::ReportStatus("Ready", 1.0f);
                });
            });
            return true;
        }
        if (act == "clear")
        {
            if (nm.navMesh) nm.navMesh->Clear();
            scene->SetDirtyFlag(true);
            ignite::EditorHostLayer::BumpSceneRevision();
            return true;
        }
    }
    if (componentType == ignite::CompType_Ragdoll && e.HasComponent<ignite::RagdollComponent>())
    {
        auto &rc = e.GetComponent<ignite::RagdollComponent>();
        if (act == "auto_generate_bones")
        {
            if (!e.HasComponent<ignite::SkeletalMeshComponent>())
            {
                SetLastError("Ragdoll auto-generation requires a SkeletalMeshComponent.");
                return false;
            }
            const auto &smc = e.GetComponent<ignite::SkeletalMeshComponent>();
            auto *am = ignite::AssetManager::GetInstance();
            if (!am || smc.handle == ignite::AssetHandle(0))
            {
                SetLastError("SkeletalMeshComponent has no mesh asset assigned.");
                return false;
            }
            if (Ref<ignite::SkeletalMesh> mesh = am->GetAsset<ignite::SkeletalMesh>(smc.handle))
            {
                const ignite::AssetHandle skelHandle = mesh->GetSkeletonHandle();
                if (skelHandle != ignite::AssetHandle(0))
                {
                    if (Ref<ignite::Skeleton> skeleton = am->GetAsset<ignite::Skeleton>(skelHandle))
                    {
                        rc.boneConfigs = ignite::RagdollInstance::AutoGenerateBoneConfigs(*skeleton, rc.totalMass);
                        scene->SetDirtyFlag(true);
                        ignite::EditorHostLayer::BumpSceneRevision();
                        return true;
                    }
                }
            }
            SetLastError("Failed to resolve skeleton for Ragdoll auto-generation.");
            return false;
        }
        if (act == "clear_bones")
        {
            rc.boneConfigs.clear();
            scene->SetDirtyFlag(true);
            ignite::EditorHostLayer::BumpSceneRevision();
            return true;
        }
    }
    if (componentType == ignite::CompType_Vehicle && e.HasComponent<ignite::VehicleComponent>())
    {
        auto &vc = e.GetComponent<ignite::VehicleComponent>();
        if (act == "reset_default_wheels")
        {
            vc.desc = ignite::physics::VehicleDesc::DefaultFourWheel();
            scene->SetDirtyFlag(true);
            ignite::EditorHostLayer::BumpSceneRevision();
            return true;
        }
        if (act == "add_wheel")
        {
            ignite::physics::WheelDesc w;
            vc.desc.wheels.push_back(w);
            scene->SetDirtyFlag(true);
            ignite::EditorHostLayer::BumpSceneRevision();
            return true;
        }
        if (act == "remove_wheel")
        {
            if (!vc.desc.wheels.empty())
            {
                vc.desc.wheels.pop_back();
                scene->SetDirtyFlag(true);
                ignite::EditorHostLayer::BumpSceneRevision();
                return true;
            }
            return false;
        }
    }
    return false;
}

IGN_API const char *Ignite_Script_GetClassListJson()
{
    s_JsonResultBuffer = "[]";
    if (ignite::ScriptEngine *se = ignite::ScriptEngine::GetInstance(); se && se->IsReady())
    {
        Json arr = Json::array();
        for (const auto &cls : se->GetEntityScriptClassStorage())
        {
            arr.push_back(cls);
        }
        s_JsonResultBuffer = arr.dump();
    }
    return s_JsonResultBuffer.c_str();
}

// ======================================
// M8/M9 Hosted Asset Editors API
// ======================================

IGN_API bool Ignite_AssetEditor_Open(uint64_t handle)
{
    return (s_EmbeddedApp && s_EmbeddedApp->GetEditorHostLayer())
        ? s_EmbeddedApp->GetEditorHostLayer()->OpenAssetEditor(handle) : false;
}

IGN_API bool Ignite_AssetEditor_Close(uint64_t handle, bool save)
{
    return (s_EmbeddedApp && s_EmbeddedApp->GetEditorHostLayer())
        ? s_EmbeddedApp->GetEditorHostLayer()->CloseAssetEditor(handle, save) : false;
}

IGN_API bool Ignite_AssetEditor_Save(uint64_t handle)
{
    return (s_EmbeddedApp && s_EmbeddedApp->GetEditorHostLayer())
        ? s_EmbeddedApp->GetEditorHostLayer()->SaveAssetEditor(handle) : false;
}

IGN_API const char *Ignite_AssetEditor_GetStateJson(uint64_t handle)
{
    s_JsonResultBuffer = (s_EmbeddedApp && s_EmbeddedApp->GetEditorHostLayer())
        ? s_EmbeddedApp->GetEditorHostLayer()->GetAssetEditorStateJson(handle) : "{}";
    return s_JsonResultBuffer.c_str();
}

IGN_API const char *Ignite_AssetEditor_GetAnimationTracksJson(uint64_t handle)
{
    s_JsonResultBuffer = (s_EmbeddedApp && s_EmbeddedApp->GetEditorHostLayer())
        ? s_EmbeddedApp->GetEditorHostLayer()->GetAssetEditorAnimationTracksJson(handle) : "{}";
    return s_JsonResultBuffer.c_str();
}

IGN_API bool Ignite_AssetEditor_SetStateJson(uint64_t handle, const char *json)
{
    return (s_EmbeddedApp && s_EmbeddedApp->GetEditorHostLayer())
        ? s_EmbeddedApp->GetEditorHostLayer()->SetAssetEditorStateJson(handle, json) : false;
}

IGN_API bool Ignite_AssetEditor_Action(uint64_t handle, const char *action, const char *payloadJson)
{
    return (s_EmbeddedApp && s_EmbeddedApp->GetEditorHostLayer())
        ? s_EmbeddedApp->GetEditorHostLayer()->AssetEditorAction(handle, action, payloadJson) : false;
}

IGN_API bool Ignite_AssetEditor_Undo(uint64_t handle)
{
    return (s_EmbeddedApp && s_EmbeddedApp->GetEditorHostLayer())
        ? s_EmbeddedApp->GetEditorHostLayer()->UndoAssetEditor(handle) : false;
}

IGN_API bool Ignite_AssetEditor_Redo(uint64_t handle)
{
    return (s_EmbeddedApp && s_EmbeddedApp->GetEditorHostLayer())
        ? s_EmbeddedApp->GetEditorHostLayer()->RedoAssetEditor(handle) : false;
}

IGN_API const char *Ignite_AssetEditor_GetUndoInfoJson(uint64_t handle)
{
    s_JsonResultBuffer = (s_EmbeddedApp && s_EmbeddedApp->GetEditorHostLayer())
        ? s_EmbeddedApp->GetEditorHostLayer()->GetAssetEditorUndoInfoJson(handle)
        : R"({"canUndo":false,"canRedo":false,"undoCount":0,"redoCount":0,"memoryBytes":0})";
    return s_JsonResultBuffer.c_str();
}

IGN_API void Ignite_AssetEditor_ResizePreview(uint64_t handle, uint32_t width, uint32_t height)
{
    if (s_EmbeddedApp && s_EmbeddedApp->GetEditorHostLayer())
        s_EmbeddedApp->GetEditorHostLayer()->ResizeAssetEditorPreview(handle, width, height);
}

IGN_API bool Ignite_AssetEditor_GetPreviewSurfaceInfo(uint64_t handle, IgniteSharedSurfaceInfo *outInfo)
{
    if (!outInfo || !s_EmbeddedApp || !s_EmbeddedApp->GetEditorHostLayer())
        return false;
    ignite::DeviceManager::SharedSurfaceInfo info{};
    if (!s_EmbeddedApp->GetEditorHostLayer()->GetAssetEditorPreviewSurfaceInfo(handle, info))
        return false;
    outInfo->sharedTextureHandle = info.sharedTextureHandle;
    outInfo->sharedFenceHandle = info.sharedFenceHandle;
    outInfo->fenceValue = info.fenceValue;
    outInfo->surfaceGeneration = info.surfaceGeneration;
    outInfo->width = info.width;
    outInfo->height = info.height;
    outInfo->dxgiFormat = info.dxgiFormat;
    outInfo->bufferIndex = info.bufferIndex;
    return true;
}

IGN_API void Ignite_AssetEditor_PreviewInput(uint64_t handle, int eventType, float x, float y, float dx, float dy, int buttons)
{
    if (s_EmbeddedApp && s_EmbeddedApp->GetEditorHostLayer())
        s_EmbeddedApp->GetEditorHostLayer()->HandleAssetEditorPreviewInput(handle, eventType, x, y, dx, dy, buttons);
}

IGN_API int Ignite_AssetEditor_GetTextureRGBA(uint64_t handle, uint8_t *outPixels, int maxBytes, int *outWidth, int *outHeight)
{
    auto *am = ignite::AssetManager::GetInstance();
    if (!am || handle == 0)
        return -1;

    Ref<ignite::Texture> tex = am->GetAsset<ignite::Texture>(ignite::AssetHandle(handle));
    if (!tex || !tex->IsReady() || !tex->GetHandle())
        return 0;

    const int srcW = tex->GetWidth();
    const int srcH = tex->GetHeight();
    if (srcW <= 0 || srcH <= 0)
        return -1;

    constexpr int kMaxPreviewDim = 512;
    const float scale = (std::max)(1.0f, (std::max)(srcW, srcH) / static_cast<float>(kMaxPreviewDim));
    const int dstW = (std::max)(1, static_cast<int>(std::round(srcW / scale)));
    const int dstH = (std::max)(1, static_cast<int>(std::round(srcH / scale)));

    if (outWidth) *outWidth = dstW;
    if (outHeight) *outHeight = dstH;

    const int requiredBytes = dstW * dstH * 4;
    if (!outPixels || maxBytes < requiredBytes)
        return 1;

    std::vector<uint8_t> rawBytes;
    uint32_t rowPitch = 0;
    uint32_t slicePitch = 0;
    if (!ignite::Texture::ReadbackTextureSubresource(tex, 0, 0, rawBytes, rowPitch, slicePitch) || rawBytes.empty())
        return -1;

    const nri::Format fmt = tex->GetFormat();
    std::vector<uint8_t> rgbaSrc(static_cast<size_t>(srcW) * srcH * 4u);
    if (fmt == nri::Format::RGBA32_SFLOAT)
    {
        for (int y = 0; y < srcH; ++y)
        {
            const float *srcRow = reinterpret_cast<const float *>(rawBytes.data() + static_cast<size_t>(y) * rowPitch);
            uint8_t *dstRow = rgbaSrc.data() + static_cast<size_t>(y) * srcW * 4u;
            for (int x = 0; x < srcW * 4; ++x)
            {
                dstRow[x] = ignite::texture_utils::FloatToByte(srcRow[x]);
            }
        }
    }
    else
    {
        const size_t tightRow = static_cast<size_t>(srcW) * 4u;
        for (int y = 0; y < srcH; ++y)
        {
            const uint8_t *srcRow = rawBytes.data() + static_cast<size_t>(y) * rowPitch;
            std::memcpy(rgbaSrc.data() + static_cast<size_t>(y) * tightRow, srcRow, tightRow);
        }
    }

    if (dstW == srcW && dstH == srcH)
    {
        std::memcpy(outPixels, rgbaSrc.data(), static_cast<size_t>(requiredBytes));
    }
    else
    {
        ignite::texture_utils::DownSample(rgbaSrc.data(), outPixels, srcW, srcH, dstW, dstH, 4);
    }
    return 1;
}

IGN_API const char *Ignite_Editor_GetEngineStatusJson()
{
    if (!s_EmbeddedApp || !s_EmbeddedApp->GetEditorHostLayer())
        return "{}";
    s_JsonResultBuffer = s_EmbeddedApp->GetEditorHostLayer()->GetEngineStatusJson();
    return s_JsonResultBuffer.c_str();
}

IGN_API bool Ignite_Editor_GetEngineStatus(IgniteEngineStatus *outStatus)
{
    return (outStatus && s_EmbeddedApp && s_EmbeddedApp->GetEditorHostLayer())
        ? s_EmbeddedApp->GetEditorHostLayer()->GetEngineStatus(outStatus) : false;
}

IGN_API bool Ignite_Scene_IsDirty()
{
    return (s_EmbeddedApp && s_EmbeddedApp->GetEditorHostLayer())
        ? s_EmbeddedApp->GetEditorHostLayer()->IsSceneDirty() : false;
}

IGN_API const char *Ignite_Assets_GetDirtyListJson()
{
    if (!s_EmbeddedApp || !s_EmbeddedApp->GetEditorHostLayer())
        return "[]";
    s_JsonResultBuffer = s_EmbeddedApp->GetEditorHostLayer()->GetDirtyAssetsJson();
    return s_JsonResultBuffer.c_str();
}

IGN_API bool Ignite_Assets_SaveHandles(const uint64_t *handles, uint32_t count, bool saveScene, bool saveProject)
{
    return (s_EmbeddedApp && s_EmbeddedApp->GetEditorHostLayer())
        ? s_EmbeddedApp->GetEditorHostLayer()->SaveDirtyAssets(handles, count, saveScene, saveProject) : false;
}

IGN_API bool Ignite_Assets_DiscardHandles(const uint64_t *handles, uint32_t count, bool discardScene, bool discardProject)
{
    return (s_EmbeddedApp && s_EmbeddedApp->GetEditorHostLayer())
        ? s_EmbeddedApp->GetEditorHostLayer()->DiscardDirtyAssets(handles, count, discardScene, discardProject) : false;
}

IGN_API bool Ignite_Prefab_EnterIsolation(uint64_t prefabHandle)
{
    return (s_EmbeddedApp && s_EmbeddedApp->GetEditorHostLayer())
        ? s_EmbeddedApp->GetEditorHostLayer()->EnterPrefabIsolation(prefabHandle) : false;
}

IGN_API bool Ignite_Prefab_ExitIsolation(bool save)
{
    return (s_EmbeddedApp && s_EmbeddedApp->GetEditorHostLayer())
        ? s_EmbeddedApp->GetEditorHostLayer()->ExitPrefabIsolation(save) : false;
}

IGN_API const char *Ignite_Prefab_GetIsolationJson()
{
    if (!s_EmbeddedApp || !s_EmbeddedApp->GetEditorHostLayer())
        return "{\"active\":false}";
    s_JsonResultBuffer = s_EmbeddedApp->GetEditorHostLayer()->GetPrefabIsolationJson();
    return s_JsonResultBuffer.c_str();
}

IGN_API bool Ignite_Prefab_GetIsolation(IgnitePrefabIsolation *outInfo)
{
    return (outInfo && s_EmbeddedApp && s_EmbeddedApp->GetEditorHostLayer())
        ? s_EmbeddedApp->GetEditorHostLayer()->GetPrefabIsolation(outInfo) : false;
}

IGN_API const char *Ignite_Project_GetScriptsDirectory()
{
    Ref<ignite::Project> project = ignite::Project::GetActive();
    if (!project)
        return "";
    s_JsonResultBuffer = project->GetScriptsDirectory().generic_string();
    return s_JsonResultBuffer.c_str();
}

IGN_API const char *Ignite_Project_GetSolutionPath()
{
    Ref<ignite::Project> project = ignite::Project::GetActive();
    if (!project)
        return "";
    s_JsonResultBuffer = project->GetSolutionFilepath().generic_string();
    return s_JsonResultBuffer.c_str();
}

IGN_API bool Ignite_Script_BuildSolution(bool forceRebuild, char *outLogBuf, uint32_t outLogBufSize)
{
    Ref<ignite::Project> project = ignite::Project::GetActive();
    if (!project)
    {
        if (outLogBuf && outLogBufSize > 0)
            std::strncpy(outLogBuf, "No active project.", outLogBufSize - 1);
        return false;
    }

    std::string log;
    const bool ok = project->BuildSolutionWithLog(forceRebuild, log);
    if (outLogBuf && outLogBufSize > 0)
    {
        const size_t n = std::min<size_t>(log.size(), static_cast<size_t>(outLogBufSize) - 1);
        if (n > 0)
            std::memcpy(outLogBuf, log.data(), n);
        outLogBuf[n] = '\0';
    }
    if (ok)
    {
        ignite::ScriptEngine::ReloadAssembly();
        ignite::EditorHostLayer::BumpSceneRevision();
    }
    return ok;
}

IGN_API bool Ignite_Script_BuildSolutionAsync(bool forceRebuild)
{
    Ref<ignite::Project> project = ignite::Project::GetActive();
    if (!project)
    {
        std::lock_guard<std::mutex> lock(s_AsyncScriptBuild.mutex);
        s_AsyncScriptBuild.state = 3;
        s_AsyncScriptBuild.revision++;
        s_AsyncScriptBuild.summary = "No active project.";
        s_AsyncScriptBuild.fullLog = "No active project.";
        return false;
    }

    {
        std::lock_guard<std::mutex> lock(s_AsyncScriptBuild.mutex);
        if (s_AsyncScriptBuild.state == 1)
            return false; // Already building
        s_AsyncScriptBuild.state = 1;
        s_AsyncScriptBuild.revision++;
        s_AsyncScriptBuild.summary = "Building C# solution...";
        s_AsyncScriptBuild.fullLog.clear();
    }

    ignite::AssetWorker::SubmitJob("Building C# Solution...", [project, forceRebuild]()
    {
        std::string log;
        const bool ok = project->BuildSolutionWithLog(forceRebuild, log);
        const std::string summary = SummarizeBuildLog(log, ok);
        {
            std::lock_guard<std::mutex> lock(s_AsyncScriptBuild.mutex);
            s_AsyncScriptBuild.fullLog = log;
            s_AsyncScriptBuild.summary = summary;
            s_AsyncScriptBuild.state = ok ? 2 : 3;
            s_AsyncScriptBuild.revision++;
        }
        if (ok)
        {
            ignite::Application::SubmitToMainThread([project]()
            {
                if (ignite::Project::GetActive() == project)
                {
                    ignite::ScriptEngine::ReloadAssembly();
                    ignite::EditorHostLayer::BumpSceneRevision();
                }
            });
        }
    });
    return true;
}

IGN_API bool Ignite_Script_GetBuildStatus(IgniteScriptBuildStatus *outStatus)
{
    if (!outStatus)
        return false;
    *outStatus = {};
    std::lock_guard<std::mutex> lock(s_AsyncScriptBuild.mutex);
    outStatus->state = s_AsyncScriptBuild.state;
    outStatus->revision = s_AsyncScriptBuild.revision;
    CopyFixedString(outStatus->summary, sizeof(outStatus->summary), s_AsyncScriptBuild.summary);
    return true;
}

IGN_API const char *Ignite_Script_GetLastBuildLog()
{
    std::lock_guard<std::mutex> lock(s_AsyncScriptBuild.mutex);
    s_JsonResultBuffer = s_AsyncScriptBuild.fullLog;
    return s_JsonResultBuffer.c_str();
}

IGN_API bool Ignite_Script_OpenInVisualStudio(const char *filePath, int line)
{
    Ref<ignite::Project> project = ignite::Project::GetActive();
    const std::filesystem::path slnxPath = project ? project->GetSolutionFilepath() : std::filesystem::path{};
    const std::filesystem::path targetFile = (filePath && *filePath) ? std::filesystem::path(filePath) : std::filesystem::path{};

    if (slnxPath.empty() && targetFile.empty())
        return false;

#ifdef _WIN32
    // Offload vswhere.exe (_popen) + Visual Studio launch to a background worker so the UI never stalls.
    ignite::AssetWorker::SubmitBackgroundJob([slnxPath, targetFile, line]()
    {
        std::string devenvPath;
        const std::string vswhere = "\"C:\\Program Files (x86)\\Microsoft Visual Studio\\Installer\\vswhere.exe\" -latest -products * -property productPath";
        if (FILE *pipe = _popen(vswhere.c_str(), "r"))
        {
            char lineBuf[1024];
            if (fgets(lineBuf, sizeof(lineBuf), pipe) != nullptr)
            {
                devenvPath = lineBuf;
                while (!devenvPath.empty() && (devenvPath.back() == '\r' || devenvPath.back() == '\n' || devenvPath.back() == ' '))
                    devenvPath.pop_back();
            }
            _pclose(pipe);
        }

        std::error_code ec;
        const std::filesystem::path devenvExe(devenvPath);
        if (!devenvPath.empty() && std::filesystem::exists(devenvExe, ec))
        {
            auto quoteWinArg = [](const std::wstring &arg) -> std::wstring
            {
                std::wstring out;
                out.reserve(arg.size() + 2);
                out.push_back(L'"');
                size_t backslashes = 0;
                for (wchar_t ch : arg)
                {
                    if (ch == L'\\')
                    {
                        ++backslashes;
                    }
                    else if (ch == L'"')
                    {
                        out.append(backslashes * 2 + 1, L'\\');
                        out.push_back(L'"');
                        backslashes = 0;
                    }
                    else
                    {
                        if (backslashes > 0)
                        {
                            out.append(backslashes, L'\\');
                            backslashes = 0;
                        }
                        out.push_back(ch);
                    }
                }
                if (backslashes > 0)
                {
                    out.append(backslashes * 2, L'\\');
                }
                out.push_back(L'"');
                return out;
            };

            std::wstring cmd = quoteWinArg(devenvExe.wstring());
            if (!slnxPath.empty() && std::filesystem::exists(slnxPath, ec))
            {
                cmd += L" " + quoteWinArg(slnxPath.wstring());
            }
            if (!targetFile.empty() && std::filesystem::exists(targetFile, ec))
            {
                cmd += L" /Edit " + quoteWinArg(targetFile.wstring());
                if (line > 0)
                {
                    cmd += L" /Command " + quoteWinArg(L"Edit.GoTo " + std::to_wstring(line));
                }
            }
            STARTUPINFOW si{};
            si.cb = sizeof(si);
            PROCESS_INFORMATION pi{};
            std::vector<wchar_t> mutableCmd(cmd.begin(), cmd.end());
            mutableCmd.push_back(L'\0');
            if (CreateProcessW(devenvExe.c_str(), mutableCmd.data(), nullptr, nullptr, FALSE, DETACHED_PROCESS, nullptr, nullptr, &si, &pi))
            {
                CloseHandle(pi.hThread);
                CloseHandle(pi.hProcess);
                return;
            }
        }

        const std::filesystem::path fallback = (!slnxPath.empty() && std::filesystem::exists(slnxPath, ec)) ? slnxPath : targetFile;
        if (!fallback.empty())
        {
            const std::wstring wpath = fallback.wstring();
            ShellExecuteW(nullptr, L"open", wpath.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
        }
    });
    return true;
#else
    (void)line;
    (void)slnxPath;
    (void)targetFile;
    return false;
#endif
}

IGN_API const char *Ignite_Script_GetExposedFieldsJson(const char *filePath)
{
    if (!filePath || !*filePath)
    {
        s_JsonResultBuffer = "{\"language\":\"Unknown\",\"className\":\"\",\"filepath\":\"\",\"fields\":[]}";
        return s_JsonResultBuffer.c_str();
    }

    std::filesystem::path absPath(filePath);
    if (absPath.is_relative())
    {
        if (Ref<ignite::Project> proj = ignite::Project::GetActive())
            absPath = proj->GetProjectFilepath(absPath);
    }

    std::string ext = absPath.extension().string();
    std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });

    nlohmann::json out = {
        { "language", ext == ".cs" ? "CSharp" : (ext == ".lua" ? "Lua" : "Unknown") },
        { "className", "" },
        { "filepath", absPath.generic_string() },
        { "fields", nlohmann::json::array() }
    };

    if (ext == ".lua")
    {
        auto luaValueToJson = [](const ignite::LuaFieldValue &val) -> nlohmann::json
        {
            return std::visit([](const auto &v) -> nlohmann::json
            {
                using T = std::decay_t<decltype(v)>;
                if constexpr (std::is_same_v<T, std::monostate>) return nullptr;
                else if constexpr (std::is_same_v<T, glm::vec2>) return nlohmann::json::array({ v.x, v.y });
                else if constexpr (std::is_same_v<T, glm::vec3>) return nlohmann::json::array({ v.x, v.y, v.z });
                else if constexpr (std::is_same_v<T, glm::vec4>) return nlohmann::json::array({ v.x, v.y, v.z, v.w });
                else return v;
            }, val);
        };

        std::error_code ec;
        if (std::filesystem::exists(absPath, ec))
        {
            const auto defs = ignite::lua::Script::GetOrInspectFields(absPath);
            for (const auto &fd : defs)
            {
                out["fields"].push_back({
                    { "name", fd.name },
                    { "type", ignite::ScriptFieldTypeToString(fd.type) },
                    { "defaultValue", luaValueToJson(fd.defaultValue) },
                    { "uiType", fd.uiType == ignite::FieldUIType::Slider ? "Slider" : "Default" },
                    { "minValue", fd.minValue },
                    { "maxValue", fd.maxValue },
                    { "hasMin", fd.hasMin },
                    { "hasMax", fd.hasMax },
                    { "speed", fd.speed },
                    { "tooltip", fd.tooltip }
                });
            }
        }
    }
    else if (ext == ".cs")
    {
        const std::string stem = absPath.stem().string();
        if (ignite::ScriptEngine *se = ignite::ScriptEngine::GetInstance())
        {
            Ref<ignite::ScriptClass> matched;
            std::string matchedName;
            const auto &classes = se->GetEntityClasses();
            if (auto proj = ignite::Project::GetActive())
            {
                const std::string qual = proj->GetInfo().name + "." + stem;
                if (auto it = classes.find(qual); it != classes.end())
                {
                    matched = it->second;
                    matchedName = it->first;
                }
            }
            if (!matched)
            {
                if (auto it = classes.find(stem); it != classes.end())
                {
                    matched = it->second;
                    matchedName = it->first;
                }
            }
            if (!matched)
            {
                const std::string suffix = "." + stem;
                for (const auto &[fullName, sc] : classes)
                {
                    if (fullName == stem || (fullName.size() >= suffix.size() && fullName.compare(fullName.size() - suffix.size(), suffix.size(), suffix) == 0))
                    {
                        matched = sc;
                        matchedName = fullName;
                        break;
                    }
                }
            }

            if (matched)
            {
                out["className"] = matchedName;
                const auto &defsMap = matched->GetFields();
                const auto &defaultsMap = matched->GetDefaultFields();
                std::vector<std::string> names = matched->GetOrderedFieldNames();
                if (names.empty())
                {
                    for (const auto &[fn, _] : defsMap)
                        names.push_back(fn);
                }

                auto serVal = [](const ignite::ScriptField &def, const ignite::ScriptInstanceField &inst) -> nlohmann::json
                {
                    switch (def.Type)
                    {
                    case ignite::ScriptFieldType::Bool:    return inst.GetValue<bool>();
                    case ignite::ScriptFieldType::Byte:    return static_cast<int>(inst.GetValue<uint8_t>());
                    case ignite::ScriptFieldType::SByte:   return static_cast<int>(inst.GetValue<int8_t>());
                    case ignite::ScriptFieldType::Short:   return static_cast<int>(inst.GetValue<int16_t>());
                    case ignite::ScriptFieldType::UShort:  return static_cast<int>(inst.GetValue<uint16_t>());
                    case ignite::ScriptFieldType::Int:
                    case ignite::ScriptFieldType::Enum:    return inst.GetValue<int32_t>();
                    case ignite::ScriptFieldType::UInt:    return inst.GetValue<uint32_t>();
                    case ignite::ScriptFieldType::Long:    return inst.GetValue<int64_t>();
                    case ignite::ScriptFieldType::ULong:
                    case ignite::ScriptFieldType::Entity:
                    case ignite::ScriptFieldType::Asset:   return inst.GetValue<uint64_t>();
                    case ignite::ScriptFieldType::Float:   return inst.GetValue<float>();
                    case ignite::ScriptFieldType::Double:  return inst.GetValue<double>();
                    case ignite::ScriptFieldType::String:  return inst.GetValue<std::string>();
                    case ignite::ScriptFieldType::Vector2: { auto v = inst.GetValue<glm::vec2>(); return nlohmann::json::array({ v.x, v.y }); }
                    case ignite::ScriptFieldType::Vector3: { auto v = inst.GetValue<glm::vec3>(); return nlohmann::json::array({ v.x, v.y, v.z }); }
                    case ignite::ScriptFieldType::Vector4:
                    case ignite::ScriptFieldType::Color:   { auto v = inst.GetValue<glm::vec4>(); return nlohmann::json::array({ v.x, v.y, v.z, v.w }); }
                    default: return nullptr;
                    }
                };

                for (const std::string &fn : names)
                {
                    auto it = defsMap.find(fn);
                    if (it == defsMap.end())
                        continue;
                    const auto &fd = it->second;
                    if (!fd.IsPublic && !fd.HasSerializeFieldAttribute)
                        continue;
                    nlohmann::json item = {
                        { "name", fn },
                        { "type", ignite::ScriptFieldTypeToString(fd.Type) },
                        { "uiType", fd.uiType == ignite::FieldUIType::Slider ? "Slider" : "Default" },
                        { "minValue", fd.minValue },
                        { "maxValue", fd.maxValue },
                        { "hasMin", fd.minValue > -FLT_MAX * 0.5f },
                        { "hasMax", fd.maxValue < FLT_MAX * 0.5f },
                        { "speed", fd.speed },
                        { "tooltip", "" },
                        { "defaultValue", defaultsMap.contains(fn) ? serVal(fd, defaultsMap.at(fn)) : nlohmann::json(nullptr) }
                    };
                    out["fields"].push_back(std::move(item));
                }
            }
        }
    }

    s_JsonResultBuffer = out.dump();
    return s_JsonResultBuffer.c_str();
}

IGN_API bool Ignite_Script_ReloadLuaFile(const char *filePath)
{
    if (!filePath || !*filePath)
        return false;

    std::filesystem::path absPath(filePath);
    if (absPath.is_relative())
    {
        if (Ref<ignite::Project> proj = ignite::Project::GetActive())
            absPath = proj->GetProjectFilepath(absPath);
    }

    ignite::lua::Script::InvalidateFieldCache(absPath);
    if (auto *am = ignite::AssetManager::GetInstance())
    {
        const ignite::AssetHandle h = am->GetAssetHandle(absPath);
        if (h != ignite::AssetHandle(0))
        {
            if (auto asset = am->GetAsset<ignite::lua::Script>(h))
            {
                asset->Reload();
            }
        }
    }
    ignite::EditorHostLayer::BumpSceneRevision();
    return true;
}

static_assert(sizeof(IgniteGizmoOverlayInfo) == 576, "IgniteGizmoOverlayInfo ABI mismatch with Rust");

IGN_API void Ignite_Agent_Configure(uint16_t preferredPort, bool disableServer, const char *watchCmdPath, const char *watchResPath, const char *scriptPath)
{
    ignite::AgentController::Get().Configure(
        preferredPort,
        disableServer,
        watchCmdPath ? watchCmdPath : "",
        watchResPath ? watchResPath : "",
        scriptPath ? scriptPath : "");
}

IGN_API bool Ignite_Viewport_GetGizmoOverlayInfo(IgniteGizmoOverlayInfo *outInfo)
{
    if (!outInfo)
        return false;
    std::memset(outInfo, 0, sizeof(IgniteGizmoOverlayInfo));
    outInfo->operation = -1;
    if (!s_EmbeddedApp || !s_EmbeddedApp->GetEditorHostLayer())
        return false;

    const auto &o = s_EmbeddedApp->GetEditorHostLayer()->GetActiveGizmoOverlay();
    outInfo->active = o.active ? 1 : 0;
    outInfo->snapping = o.snapping ? 1 : 0;
    outInfo->symmetric = o.symmetric ? 1 : 0;
    outInfo->aspectLocked = o.aspectLocked ? 1 : 0;
    outInfo->operation = static_cast<int32_t>(o.operation);
    outInfo->mode = static_cast<int32_t>(o.mode);
    std::memcpy(outInfo->translationDelta, &o.translationDelta.x, sizeof(float) * 3);
    std::memcpy(outInfo->worldTranslationDelta, &o.worldTranslationDelta.x, sizeof(float) * 3);
    outInfo->translationDistance = o.translationDistance;
    std::memcpy(outInfo->currentPosition, &o.currentPosition.x, sizeof(float) * 3);
    outInfo->rotationAngleDeg = o.rotationAngleDeg;
    std::memcpy(outInfo->scaleFactors, &o.scaleFactors.x, sizeof(float) * 3);
    std::memcpy(outInfo->currentScale, &o.currentScale.x, sizeof(float) * 3);
    std::memcpy(outInfo->dimensions, &o.dimensions.x, sizeof(float) * 3);
    std::memcpy(outInfo->dimensionDelta, &o.dimensionDelta.x, sizeof(float) * 3);
    std::memcpy(outInfo->accentColor, &o.accentColor.x, sizeof(float) * 4);
    outInfo->anchorScreen[0] = o.primaryAnchorScreen.x;
    outInfo->anchorScreen[1] = o.primaryAnchorScreen.y;
    CopyFixedString(outInfo->titleText, sizeof(outInfo->titleText), o.titleText);
    CopyFixedString(outInfo->primaryText, sizeof(outInfo->primaryText), o.primaryText);
    CopyFixedString(outInfo->secondaryText, sizeof(outInfo->secondaryText), o.secondaryText);
    std::string badges;
    for (size_t i = 0; i < o.badges.size(); ++i)
    {
        if (i > 0) badges += " | ";
        badges += o.badges[i];
    }
    CopyFixedString(outInfo->badgesText, sizeof(outInfo->badgesText), badges);
    return o.active;
}

IGN_API void Ignite_Viewport_SetVertexSnapEnabled(bool enabled)
{
    if (s_EmbeddedApp && s_EmbeddedApp->GetEditorHostLayer())
        s_EmbeddedApp->GetEditorHostLayer()->SetVertexSnapEnabled(enabled);
}

IGN_API bool Ignite_Viewport_GetVertexSnapEnabled()
{
    return (s_EmbeddedApp && s_EmbeddedApp->GetEditorHostLayer())
        ? s_EmbeddedApp->GetEditorHostLayer()->GetVertexSnapEnabled() : false;
}

IGN_API bool Ignite_Viewport_IsPhysicsGrabActive()
{
    return (s_EmbeddedApp && s_EmbeddedApp->GetEditorHostLayer())
        ? s_EmbeddedApp->GetEditorHostLayer()->IsPhysicsGrabActive() : false;
}

IGN_API void Ignite_Viewport_SetShowWorldIcons(bool enabled)
{
    if (s_EmbeddedApp && s_EmbeddedApp->GetEditorHostLayer())
    {
        if (auto sr = s_EmbeddedApp->GetEditorHostLayer()->GetSceneRenderer())
            sr->sceneRenderSettings.showWorldIcons = enabled;
    }
}

IGN_API bool Ignite_Viewport_GetShowWorldIcons()
{
    if (s_EmbeddedApp && s_EmbeddedApp->GetEditorHostLayer())
    {
        if (auto sr = s_EmbeddedApp->GetEditorHostLayer()->GetSceneRenderer())
            return sr->sceneRenderSettings.showWorldIcons;
    }
    return true;
}

IGN_API void Ignite_Viewport_SetDpiScale(float dpiScale)
{
    if (s_EmbeddedApp && s_EmbeddedApp->GetEditorHostLayer())
        s_EmbeddedApp->GetEditorHostLayer()->SetViewportDpiScale(dpiScale);
}

IGN_API void Ignite_GameViewport_SetDpiScale(float dpiScale)
{
    if (s_EmbeddedApp && s_EmbeddedApp->GetEditorHostLayer())
        s_EmbeddedApp->GetEditorHostLayer()->SetGameViewportDpiScale(dpiScale);
}

IGN_API void Ignite_EditorViewport_SetActive(bool active)
{
    if (s_EmbeddedApp && s_EmbeddedApp->GetEditorHostLayer())
        s_EmbeddedApp->GetEditorHostLayer()->SetEditorViewportActive(active);
}

IGN_API void Ignite_AssetEditor_SetActive(uint64_t handle, bool active)
{
    if (s_EmbeddedApp && s_EmbeddedApp->GetEditorHostLayer())
        s_EmbeddedApp->GetEditorHostLayer()->SetAssetEditorActive(handle, active);
}

IGN_API void Ignite_GameViewport_InjectMouseDelta(float dx, float dy)
{
    if (!ignite::validation::IsFiniteFloat(dx) || !ignite::validation::IsFiniteFloat(dy))
        return;

    if (ignite::InputSystem::IsGameplayInputEnabled())
    {
        if (auto *activeInput = ignite::InputSystem::GetActiveSystem())
            activeInput->AddMouseDelta(dx, dy);

        // Advance virtual unclamped gameplay mouse position so scripts that diff GetMousePosition()
        // receive infinite smooth 360-degree camera rotation during cursor capture.
        const glm::vec2 cur = ignite::InputSystem::GetGameplayMousePosition();
        ignite::InputSystem::SetGameplayMousePosition(cur.x + dx, cur.y + dy, true);
    }
}

IGN_API bool Ignite_GameViewport_IsMouseOverUI(float x, float y)
{
    return ignite::GameUISystem::IsMouseOverUI(x, y);
}

IGN_API int Ignite_Input_GetCursorMode()
{
    return static_cast<int>(ignite::InputSystem::GetCursorMode());
}

IGN_API int Ignite_Input_GetRequestedCursorMode()
{
    return static_cast<int>(ignite::InputSystem::GetRequestedCursorMode());
}

IGN_API void Ignite_Input_SetCursorForceUnlocked(bool unlocked)
{
    ignite::InputSystem::SetCursorForceUnlocked(unlocked);
}

// ======================================
// RmlUi Live Studio API
// ======================================
IGN_API bool Ignite_UIStudio_Open()
{
    return (s_EmbeddedApp && s_EmbeddedApp->GetEditorHostLayer())
        ? s_EmbeddedApp->GetEditorHostLayer()->UIStudioOpen() : false;
}

IGN_API void Ignite_UIStudio_Close()
{
    if (s_EmbeddedApp && s_EmbeddedApp->GetEditorHostLayer())
        s_EmbeddedApp->GetEditorHostLayer()->UIStudioClose();
}

IGN_API void Ignite_UIStudio_SetActive(bool active)
{
    if (s_EmbeddedApp && s_EmbeddedApp->GetEditorHostLayer())
        s_EmbeddedApp->GetEditorHostLayer()->UIStudioSetActive(active);
}

IGN_API void Ignite_UIStudio_SetSources(const char *rml, const char *rcss, const char *baseDir, const char *docPath)
{
    if (s_EmbeddedApp && s_EmbeddedApp->GetEditorHostLayer())
        s_EmbeddedApp->GetEditorHostLayer()->UIStudioSetSources(rml, rcss, baseDir, docPath);
}

IGN_API void Ignite_UIStudio_SetSettingsJson(const char *jsonStr)
{
    if (s_EmbeddedApp && s_EmbeddedApp->GetEditorHostLayer())
        s_EmbeddedApp->GetEditorHostLayer()->UIStudioSetSettingsJson(jsonStr);
}

IGN_API bool Ignite_UIStudio_GetSharedSurfaceInfo(IgniteSharedSurfaceInfo *outInfo)
{
    if (!outInfo || !s_EmbeddedApp || !s_EmbeddedApp->GetEditorHostLayer())
        return false;
    ignite::DeviceManager::SharedSurfaceInfo info{};
    if (!s_EmbeddedApp->GetEditorHostLayer()->UIStudioGetSharedSurfaceInfo(info))
        return false;

    outInfo->sharedTextureHandle = info.sharedTextureHandle;
    outInfo->sharedFenceHandle = info.sharedFenceHandle;
    outInfo->fenceValue = info.fenceValue;
    outInfo->surfaceGeneration = info.surfaceGeneration;
    outInfo->width = info.width;
    outInfo->height = info.height;
    outInfo->dxgiFormat = info.dxgiFormat;
    outInfo->bufferIndex = info.bufferIndex;
    return true;
}

IGN_API void Ignite_UIStudio_InjectMouseMove(float x, float y, bool hovered)
{
    if (s_EmbeddedApp && s_EmbeddedApp->GetEditorHostLayer())
        s_EmbeddedApp->GetEditorHostLayer()->UIStudioInjectMouseMove(x, y, hovered);
}

IGN_API bool Ignite_UIStudio_InjectMouseButton(int rmlBtn, bool isDown, float x, float y)
{
    return (s_EmbeddedApp && s_EmbeddedApp->GetEditorHostLayer())
        ? s_EmbeddedApp->GetEditorHostLayer()->UIStudioInjectMouseButton(rmlBtn, isDown, x, y) : false;
}

IGN_API bool Ignite_UIStudio_InjectMouseWheel(float dx, float dy)
{
    return (s_EmbeddedApp && s_EmbeddedApp->GetEditorHostLayer())
        ? s_EmbeddedApp->GetEditorHostLayer()->UIStudioInjectMouseWheel(dx, dy) : false;
}

IGN_API const char *Ignite_UIStudio_PickElementJson(float x, float y)
{
    s_JsonResultBuffer = (s_EmbeddedApp && s_EmbeddedApp->GetEditorHostLayer())
        ? s_EmbeddedApp->GetEditorHostLayer()->UIStudioPickElementJson(x, y) : R"({"found":false})";
    return s_JsonResultBuffer.c_str();
}

IGN_API const char *Ignite_UIStudio_GetDomTreeJson()
{
    s_JsonResultBuffer = (s_EmbeddedApp && s_EmbeddedApp->GetEditorHostLayer())
        ? s_EmbeddedApp->GetEditorHostLayer()->UIStudioGetDomTreeJson() : "[]";
    return s_JsonResultBuffer.c_str();
}

IGN_API const char *Ignite_UIStudio_GetDiagnosticsJson()
{
    s_JsonResultBuffer = (s_EmbeddedApp && s_EmbeddedApp->GetEditorHostLayer())
        ? s_EmbeddedApp->GetEditorHostLayer()->UIStudioGetDiagnosticsJson() : "[]";
    return s_JsonResultBuffer.c_str();
}

IGN_API void Ignite_UIStudio_ClearDiagnostics()
{
    if (s_EmbeddedApp && s_EmbeddedApp->GetEditorHostLayer())
        s_EmbeddedApp->GetEditorHostLayer()->UIStudioClearDiagnostics();
}

IGN_API const char *Ignite_UIStudio_GetMockBindingsJson()
{
    s_JsonResultBuffer = (s_EmbeddedApp && s_EmbeddedApp->GetEditorHostLayer())
        ? s_EmbeddedApp->GetEditorHostLayer()->UIStudioGetMockBindingsJson() : "[]";
    return s_JsonResultBuffer.c_str();
}

IGN_API void Ignite_UIStudio_SetMockValueJson(const char *jsonStr)
{
    if (s_EmbeddedApp && s_EmbeddedApp->GetEditorHostLayer())
        s_EmbeddedApp->GetEditorHostLayer()->UIStudioSetMockValueJson(jsonStr);
}

// ======================================
// Export & Packaging API
// ======================================
namespace
{
    struct AsyncExportState
    {
        std::mutex mutex;
        std::thread worker;
        std::atomic<bool> cancelRequested{ false };
        int32_t state = 0; // 0 = idle, 1 = running, 2 = succeeded, 3 = failed, 4 = cancelled
        float progress = 0.0f;
        uint64_t revision = 0;
        uint64_t filesCopied = 0;
        uint64_t totalBytesCopied = 0;
        uint32_t brokenReferenceCount = 0;
        std::string status = "Idle";
        std::string error;
        std::string outputExecutable;
        std::string outputPackPath;
        std::string logBuffer;

        ~AsyncExportState()
        {
            cancelRequested.store(true);
            if (worker.joinable())
                worker.join();
        }
    };

    AsyncExportState s_AsyncExport;

    void CopyFixedCStr(char *dst, size_t dstSize, const std::string &src)
    {
        if (!dst || dstSize == 0)
            return;
        const size_t n = std::min(src.size(), dstSize - 1);
        if (n > 0)
            std::memcpy(dst, src.data(), n);
        dst[n] = '\0';
    }
}

IGN_API bool Ignite_Export_Start(const IgniteExportConfig *config)
{
    if (!config)
        return false;

    Ref<ignite::Project> project = ignite::Project::GetActive();
    if (!project)
    {
        std::lock_guard<std::mutex> lock(s_AsyncExport.mutex);
        s_AsyncExport.state = 3;
        s_AsyncExport.progress = 0.0f;
        ++s_AsyncExport.revision;
        s_AsyncExport.status = "No active project.";
        s_AsyncExport.error = "Cannot export: no project is currently open.";
        s_AsyncExport.logBuffer = "[Error] Cannot export: no project is currently open.\n";
        return false;
    }

    {
        std::lock_guard<std::mutex> lock(s_AsyncExport.mutex);
        if (s_AsyncExport.state == 1)
            return false;
    }

    if (s_AsyncExport.worker.joinable())
        s_AsyncExport.worker.join();

    ignite::PackageBuildConfig pkgCfg;
    pkgCfg.targetPlatform = (config->targetPlatform == 1)
        ? ignite::PackageTargetPlatform::Android
        : ignite::PackageTargetPlatform::Windows;
    pkgCfg.packAssets = (config->packAssets != 0);
    pkgCfg.includeDedicatedServer = (config->includeDedicatedServer != 0);
    pkgCfg.includePdbs = (config->includePdbs != 0);
    pkgCfg.buildScriptAssembly = (config->buildScriptAssembly != 0);
    pkgCfg.overwriteExisting = (config->overwriteExisting != 0);
    pkgCfg.autoBuildMissingRuntime = false;

    std::string outDirStr(config->outputDir, strnlen(config->outputDir, sizeof(config->outputDir)));
    if (!outDirStr.empty())
        pkgCfg.outputDirectory = outDirStr;
    std::string exeNameStr(config->executableName, strnlen(config->executableName, sizeof(config->executableName)));
    if (!exeNameStr.empty())
        pkgCfg.executableName = exeNameStr;

    const int32_t cfgIndex = config->configuration;
    const ignite::ProjectConfiguration prevConfig = project->GetInfo().configuration;
    ignite::ProjectConfiguration targetConfig = ignite::ProjectConfiguration::Release;
    if (cfgIndex == 0) targetConfig = ignite::ProjectConfiguration::Debug;
    else if (cfgIndex == 2) targetConfig = ignite::ProjectConfiguration::Shipping;

    pkgCfg.android.releaseBuild = (targetConfig != ignite::ProjectConfiguration::Debug);

    {
        std::lock_guard<std::mutex> lock(s_AsyncExport.mutex);
        s_AsyncExport.cancelRequested.store(false);
        s_AsyncExport.state = 1;
        s_AsyncExport.progress = 0.02f;
        ++s_AsyncExport.revision;
        s_AsyncExport.filesCopied = 0;
        s_AsyncExport.totalBytesCopied = 0;
        s_AsyncExport.brokenReferenceCount = 0;
        s_AsyncExport.status = "Analyzing asset dependencies...";
        s_AsyncExport.error.clear();
        s_AsyncExport.outputExecutable.clear();
        s_AsyncExport.outputPackPath.clear();
        s_AsyncExport.logBuffer = "[Info] Starting standalone export...\n";
    }

    s_AsyncExport.worker = std::thread([project, pkgCfg, targetConfig, prevConfig]() mutable
    {
        auto appendLog = [](const char *tag, const std::string &msg)
        {
            std::lock_guard<std::mutex> lock(s_AsyncExport.mutex);
            s_AsyncExport.logBuffer += "[";
            s_AsyncExport.logBuffer += tag;
            s_AsyncExport.logBuffer += "] ";
            s_AsyncExport.logBuffer += msg;
            s_AsyncExport.logBuffer += "\n";
            ++s_AsyncExport.revision;
        };

        const ignite::AssetCookReport depReport = ignite::AssetCooker::AnalyzeDependencies(project.get());
        {
            std::lock_guard<std::mutex> lock(s_AsyncExport.mutex);
            s_AsyncExport.brokenReferenceCount = static_cast<uint32_t>(depReport.brokenReferences.size());
            s_AsyncExport.progress = 0.06f;
            ++s_AsyncExport.revision;
        }
        appendLog("Info", std::format("Dependency walk complete: {} reachable / {} indexed ({} broken ref(s)).",
            depReport.reachableAssetCount, depReport.totalRegistryAssets, depReport.brokenReferences.size()));
        for (const std::string &broken : depReport.brokenReferences)
            appendLog("Warn", broken);

        if (s_AsyncExport.cancelRequested.load())
        {
            std::lock_guard<std::mutex> lock(s_AsyncExport.mutex);
            s_AsyncExport.state = 4;
            s_AsyncExport.status = "Cancelled";
            ++s_AsyncExport.revision;
            return;
        }

        pkgCfg.progressCallback = [](std::string_view status, float progress)
        {
            std::lock_guard<std::mutex> lock(s_AsyncExport.mutex);
            s_AsyncExport.status.assign(status.data(), status.size());
            s_AsyncExport.progress = std::clamp(progress, 0.0f, 1.0f);
            ++s_AsyncExport.revision;
        };
        pkgCfg.logCallback = [](ignite::PackageLogLevel level, std::string_view message)
        {
            const char *tag = (level == ignite::PackageLogLevel::Error) ? "Error"
                            : (level == ignite::PackageLogLevel::Warning) ? "Warn" : "Info";
            std::lock_guard<std::mutex> lock(s_AsyncExport.mutex);
            s_AsyncExport.logBuffer += "[";
            s_AsyncExport.logBuffer += tag;
            s_AsyncExport.logBuffer += "] ";
            s_AsyncExport.logBuffer.append(message.data(), message.size());
            s_AsyncExport.logBuffer += "\n";
            ++s_AsyncExport.revision;
        };

        project->GetInfo().configuration = targetConfig;
        const ignite::PackageBuildResult res = ignite::GamePackager::PackageProject(project.get(), pkgCfg);
        project->GetInfo().configuration = prevConfig;

        std::lock_guard<std::mutex> lock(s_AsyncExport.mutex);
        if (s_AsyncExport.cancelRequested.load())
        {
            s_AsyncExport.state = 4;
            s_AsyncExport.status = "Cancelled";
        }
        else if (res.success)
        {
            s_AsyncExport.state = 2;
            s_AsyncExport.progress = 1.0f;
            s_AsyncExport.status = "Export complete.";
            s_AsyncExport.filesCopied = static_cast<uint64_t>(res.filesCopied);
            s_AsyncExport.totalBytesCopied = res.totalBytesCopied;
            s_AsyncExport.outputExecutable = res.executablePath.generic_string();
            s_AsyncExport.outputPackPath = res.assetPackPath.generic_string();
            s_AsyncExport.logBuffer += "[Info] Export succeeded: " + s_AsyncExport.outputExecutable + "\n";
        }
        else
        {
            s_AsyncExport.state = 3;
            s_AsyncExport.status = "Export failed.";
            s_AsyncExport.error = res.errorMessage;
            s_AsyncExport.logBuffer += "[Error] " + res.errorMessage + "\n";
        }
        ++s_AsyncExport.revision;
    });

    return true;
}

IGN_API bool Ignite_Export_PollProgress(IgniteExportProgress *outProgress)
{
    if (!outProgress)
        return false;
    std::memset(outProgress, 0, sizeof(*outProgress));
    std::lock_guard<std::mutex> lock(s_AsyncExport.mutex);
    outProgress->state = s_AsyncExport.state;
    outProgress->progress = s_AsyncExport.progress;
    outProgress->revision = s_AsyncExport.revision;
    outProgress->filesCopied = s_AsyncExport.filesCopied;
    outProgress->totalBytesCopied = s_AsyncExport.totalBytesCopied;
    outProgress->brokenReferenceCount = s_AsyncExport.brokenReferenceCount;
    CopyFixedCStr(outProgress->status, sizeof(outProgress->status), s_AsyncExport.status);
    CopyFixedCStr(outProgress->error, sizeof(outProgress->error), s_AsyncExport.error);
    CopyFixedCStr(outProgress->outputExecutable, sizeof(outProgress->outputExecutable), s_AsyncExport.outputExecutable);
    CopyFixedCStr(outProgress->outputPackPath, sizeof(outProgress->outputPackPath), s_AsyncExport.outputPackPath);
    return true;
}

IGN_API const char *Ignite_Export_GetLog()
{
    std::lock_guard<std::mutex> lock(s_AsyncExport.mutex);
    s_JsonResultBuffer = s_AsyncExport.logBuffer;
    return s_JsonResultBuffer.c_str();
}

IGN_API void Ignite_Export_Cancel()
{
    s_AsyncExport.cancelRequested.store(true);
}

}

