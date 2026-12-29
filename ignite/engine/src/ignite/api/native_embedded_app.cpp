// Copyright (c) 2026 Evangelion Manuhutu

#include "native_embedded_app.h"
#include "ignite/scene/scene.hpp"

#include "editor_host_layer.h"

namespace ignite
{
    NativeEmbeddedApp::NativeEmbeddedApp(const ApplicationCreateInfo &createInfo)
        : Application(createInfo)
    {
        m_EditorHostLayer = new EditorHostLayer(createInfo.width, createInfo.height);
        PushLayer(m_EditorHostLayer);
    }

    void NativeEmbeddedApp::ResizeEmbedded(uint32_t width, uint32_t height)
    {
        Application::Resize(width, height);
        if (m_EditorHostLayer)
        {
            m_EditorHostLayer->Resize(width, height);
        }
    }

    void NativeEmbeddedApp::ResizeCamera(uint32_t width, uint32_t height)
    {
        if (m_EditorHostLayer)
        {
            m_EditorHostLayer->ResizeCamera(width, height);
        }
    }

    void NativeEmbeddedApp::SetCameraNavigationMode(int mode)
    {
        if (m_EditorHostLayer)
        {
            m_EditorHostLayer->SetNavigationMode(mode);
        }
    }

    int NativeEmbeddedApp::GetCameraNavigationMode() const
    {
        if (m_EditorHostLayer)
        {
            return m_EditorHostLayer->GetNavigationMode();
        }
        return 0;
    }

    void NativeEmbeddedApp::SetActiveScene(const Ref<Scene> &scene)
    {
        if (m_EditorHostLayer)
        {
            m_EditorHostLayer->SetActiveScene(scene);
        }
    }

    bool NativeEmbeddedApp::SceneNew()
    {
        return m_EditorHostLayer ? m_EditorHostLayer->SceneNew() : false;
    }

    bool NativeEmbeddedApp::SceneOpen(const std::filesystem::path &filepath)
    {
        return m_EditorHostLayer ? m_EditorHostLayer->SceneOpen(filepath) : false;
    }

    bool NativeEmbeddedApp::SceneSave()
    {
        return m_EditorHostLayer ? m_EditorHostLayer->SceneSave() : false;
    }

    bool NativeEmbeddedApp::SceneSave(const std::filesystem::path &filepath)
    {
        return m_EditorHostLayer ? m_EditorHostLayer->SceneSave(filepath) : false;
    }

    uint64_t NativeEmbeddedApp::GetCurrentSceneHandle() const
    {
        return m_EditorHostLayer ? static_cast<uint64_t>(m_EditorHostLayer->GetCurrentSceneHandle()) : 0;
    }

    uint64_t NativeEmbeddedApp::GetActiveSceneHandle() const
    {
        return m_EditorHostLayer ? static_cast<uint64_t>(m_EditorHostLayer->GetActiveSceneHandle()) : 0;
    }

    const std::filesystem::path &NativeEmbeddedApp::GetCurrentSceneFilePath() const
    {
        static const std::filesystem::path s_EmptyPath;
        return m_EditorHostLayer ? m_EditorHostLayer->GetCurrentSceneFilePath() : s_EmptyPath;
    }

    bool NativeEmbeddedApp::IsCurrentSceneSaved() const
    {
        return m_EditorHostLayer ? m_EditorHostLayer->IsCurrentSceneSaved() : false;
    }


    void NativeEmbeddedApp::ScenePlay()
    {
        if (m_EditorHostLayer)
        {
            m_EditorHostLayer->ScenePlay();
        }
    }

    void NativeEmbeddedApp::SceneSimulate()
    {
        if (m_EditorHostLayer)
        {
            m_EditorHostLayer->SceneSimulate();
        }
    }

    void NativeEmbeddedApp::SceneStop()
    {
        if (m_EditorHostLayer)
        {
            m_EditorHostLayer->SceneStop();
        }
    }

    void NativeEmbeddedApp::ScenePause()
    {
        if (m_EditorHostLayer)
        {
            m_EditorHostLayer->ScenePause();
        }
    }

    void NativeEmbeddedApp::SceneStepFrame(int frames)
    {
        if (m_EditorHostLayer)
        {
            m_EditorHostLayer->SceneStepFrame(frames);
        }
    }

    int NativeEmbeddedApp::SceneGetState() const
    {
        return m_EditorHostLayer ? m_EditorHostLayer->SceneGetState() : static_cast<int>(ESceneState::Stop);
    }

    void NativeEmbeddedApp::SetPieEjected(bool ejected)
    {
        if (m_EditorHostLayer)
        {
            m_EditorHostLayer->SetPieEjected(ejected);
        }
    }

    bool NativeEmbeddedApp::IsPieEjected() const
    {
        return m_EditorHostLayer ? m_EditorHostLayer->IsPieEjected() : false;
    }

    bool NativeEmbeddedApp::ProjectSave()
    {
        return m_EditorHostLayer ? m_EditorHostLayer->ProjectSave() : false;
    }

    bool NativeEmbeddedApp::ProjectClose()
    {
        return m_EditorHostLayer ? m_EditorHostLayer->ProjectClose() : false;
    }

    uint64_t NativeEmbeddedApp::PickEntity(float mouseX, float mouseY, uint32_t viewportWidth, uint32_t viewportHeight, bool isDoubleClick, bool isShiftDown)
    {
        return m_EditorHostLayer ? static_cast<uint64_t>(m_EditorHostLayer->PickEntity(mouseX, mouseY, viewportWidth, viewportHeight, isDoubleClick, isShiftDown)) : 0u;
    }

    void NativeEmbeddedApp::SelectSingleEntityFromViewport(uint64_t uuid)
    {
        if (m_EditorHostLayer)
            m_EditorHostLayer->SelectSingleEntityFromViewport(UUID(uuid));
    }

    void NativeEmbeddedApp::SyncSingleSelection(uint64_t uuid)
    {
        if (m_EditorHostLayer)
            m_EditorHostLayer->SyncSingleSelection(UUID(uuid));
    }

    void NativeEmbeddedApp::AddEntityToSelectionFromViewport(uint64_t uuid)
    {
        if (m_EditorHostLayer)
            m_EditorHostLayer->AddEntityToSelectionFromViewport(UUID(uuid));
    }

    void NativeEmbeddedApp::DeselectEntityFromViewport(uint64_t uuid)
    {
        if (m_EditorHostLayer)
            m_EditorHostLayer->DeselectEntityFromViewport(UUID(uuid));
    }

    bool NativeEmbeddedApp::IsEntitySelected(uint64_t uuid) const
    {
        return m_EditorHostLayer ? m_EditorHostLayer->IsEntitySelected(UUID(uuid)) : false;
    }

    void NativeEmbeddedApp::ClearSelectionFromViewport()
    {
        if (m_EditorHostLayer)
            m_EditorHostLayer->ClearSelectionFromViewport();
    }

    void NativeEmbeddedApp::SyncClearSelection()
    {
        if (m_EditorHostLayer)
            m_EditorHostLayer->SyncClearSelection();
    }

    void NativeEmbeddedApp::SyncSelectedEntities(const uint64_t *uuids, uint32_t count)
    {
        if (m_EditorHostLayer)
            m_EditorHostLayer->SyncSelectedEntities(uuids, count);
    }

    uint32_t NativeEmbeddedApp::GetSelectedEntities(uint64_t *outUuids, uint32_t maxCount) const
    {
        return m_EditorHostLayer ? m_EditorHostLayer->GetSelectedEntities(outUuids, maxCount) : 0;
    }

    uint32_t NativeEmbeddedApp::GetSelectedEntityCount() const
    {
        return m_EditorHostLayer ? m_EditorHostLayer->GetSelectedEntityCount() : 0;
    }

    uint64_t NativeEmbeddedApp::GetSelectedEntity() const
    {
        return m_EditorHostLayer ? static_cast<uint64_t>(m_EditorHostLayer->GetSelectedEntityUUID()) : 0;
    }

    void NativeEmbeddedApp::SetEntitySelectedCallback(void (*callback)(uint64_t uuid, bool isMultiSelect))
    {
        if (m_EditorHostLayer)
            m_EditorHostLayer->SetEntitySelectedCallback(callback);
    }

    void NativeEmbeddedApp::SetGizmoOperation(int op)
    {
        if (m_EditorHostLayer)
            m_EditorHostLayer->SetGizmoOperation(op);
    }

    int NativeEmbeddedApp::GetGizmoOperation() const
    {
        return m_EditorHostLayer ? m_EditorHostLayer->GetGizmoOperation() : -1;
    }

    void NativeEmbeddedApp::CycleGizmoOperation()
    {
        if (m_EditorHostLayer)
            m_EditorHostLayer->CycleGizmoOperation();
    }

    void NativeEmbeddedApp::SetGizmoMode(int mode)
    {
        if (m_EditorHostLayer)
            m_EditorHostLayer->SetGizmoMode(mode);
    }

    int NativeEmbeddedApp::GetGizmoMode() const
    {
        return m_EditorHostLayer ? m_EditorHostLayer->GetGizmoMode() : 0;
    }

    void NativeEmbeddedApp::SetSnapEnabled(bool enabled)
    {
        if (m_EditorHostLayer)
            m_EditorHostLayer->SetSnapEnabled(enabled);
    }

    bool NativeEmbeddedApp::GetSnapEnabled() const
    {
        return m_EditorHostLayer ? m_EditorHostLayer->GetSnapEnabled() : false;
    }

    void NativeEmbeddedApp::SetSnapValue(int op, float value)
    {
        if (m_EditorHostLayer)
            m_EditorHostLayer->SetSnapValue(op, value);
    }

    float NativeEmbeddedApp::GetSnapValue(int op) const
    {
        return m_EditorHostLayer ? m_EditorHostLayer->GetSnapValue(op) : 0.0f;
    }

    void NativeEmbeddedApp::SetGizmoOperationChangedCallback(void (*callback)(int op))
    {
        if (m_EditorHostLayer)
            m_EditorHostLayer->SetGizmoOperationChangedCallback(callback);
    }
}
