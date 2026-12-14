// Copyright (c) 2026 Evangelion Manuhutu | IGNITE STUDIO

#pragma once
#ifndef IGN_EDITOR_INSPECTOR_PANEL_HPP
#define IGN_EDITOR_INSPECTOR_PANEL_HPP

#include "panels/ipanel.hpp"
#include "inspector_context.hpp"

namespace ignite
{
    class InspectorPanel final : public IPanel
    {
    public:
        static constexpr uint32_t kMaxInspectorPanels = 10;

        explicit InspectorPanel(const char *windowTitle, EditorLayer *editor);
        ~InspectorPanel() override;

        void OnGuiRender() override;

        bool IsLocked() const { return m_IsLocked; }
        void SetLocked(bool locked) { m_IsLocked = locked; }

        const InspectorTarget &GetTarget() const { return m_Target; }
        void SetTarget(const InspectorTarget &target) { m_Target = target; }

        bool WasInteractingWithAsset(AssetHandle handle) const
        {
            return handle != AssetHandle(0) && m_InteractedAssetHandle == handle && m_InteractedWithAssetThisFrame;
        }

        bool IsInspectingAsset(AssetHandle handle) const
        {
            return m_IsOpen && handle != AssetHandle(0)
                && m_Target.kind == InspectorTargetKind::AssetEditor
                && m_Target.assetHandle == handle;
        }

    private:
        void RenderToolbar(const std::string &contextLabel, const char *contextIcon, const glm::vec4 &contextColor);
        void RenderSceneEntityInspector(Scene *scene, Entity selectedEntity);
        void RenderAddComponentPopup(Scene *scene, Entity selectedEntity);

        bool m_IsLocked = false;
        InspectorTarget m_Target;
        InspectorScratchState m_Scratch;

        bool m_InteractedWithAssetThisFrame = false;
        AssetHandle m_InteractedAssetHandle = AssetHandle(0);
    };
}

#endif
