// Copyright (c) 2026 Evangelion Manuhutu

#pragma once
#ifndef ANIMATION_PANEL_HPP
#define ANIMATION_PANEL_HPP

#include "ipanel.hpp"
#include "asset_editor_data.hpp"


#include "ignite/asset/asset.hpp"
#include "ignite/core/command.hpp"
#include "ignite/core/input/mouse_event.hpp"
#include "ignite/core/signal_bus.hpp"
#include "ignite/core/signals/asset_signal.hpp"

namespace ignite
{
    class WidgetCanvas;
    class Material;
    class Texture;
    class SpriteSheet;
    class Material2D;
    class Animation2D;
    class SkeletalAnimation;
    class AnimationMontage;
    class BlendSpace;
    class LocomotionController;
    class AnimatorController;
    class AnimatorController2D;
    class ScriptableObject;
    class Skeleton;
    class Mesh;

	struct CreateAssetRequest
	{
		Ref<Asset> asset;
		AssetType type = AssetType::Invalid;
		std::filesystem::path targetDirectory;
		char nameBuffer[256] = "NewAsset";
		bool open = false;
	};

	class AssetEditorPanel : public IPanel
    {
    public:
        AssetEditorPanel(const char *windowTitle, EditorLayer *editor);
        ~AssetEditorPanel();

        virtual void OnAttach() override;
        virtual void OnDetach() override;

        virtual void OnUpdate(float deltaTime) override;
        virtual void OnRender(RenderTarget *framebuffer) override;

        virtual void OnGuiRender() override;
        virtual void OnEvent(Event &event) override;

        bool OnAssetEditorOpenSignal(const AssetEditorOpenSignal &signal);
        bool OnAssetEditorCreateSignal(const AssetEditorCreateSignal &signal);
        bool OnMouseScrollEvent(MouseScrolledEvent &event);
        void CloseAllAssetEditors();

        bool DrawAssetEditorHeader(UI::AssetEditorData &assetData);
        bool BeginAssetEditorWindow(UI::AssetEditorData &assetData, bool &isOpen, const ImVec2 &windowSize, const ImVec2 &minWindowSize, ImGuiWindowFlags flags);

        void UIAssetEditorClosePopup(UI::AssetEditorData &assetData, bool &isOpen);

        void UIWidgetEditor(UI::AssetEditorData &assetData);
        void UIMaterial2DEditor(UI::AssetEditorData &assetData);
        void UISpriteSheet2DEditor(UI::AssetEditorData &assetData);
        void UIAnimation2DEditor(UI::AssetEditorData &assetData);
        void UIAnimatorController2DEditor(UI::AssetEditorData &assetData);
        void UIStaticMeshEditor(UI::AssetEditorData &assetData);
        void UISkeletalMeshEditor(UI::AssetEditorData &assetData);
        void UISkeletonEditor(UI::AssetEditorData &assetData);
        void UISkeletalAnimationEditor(UI::AssetEditorData &assetData);
        void UIAnimationMontageEditor(UI::AssetEditorData &assetData);
        void UIAnimatorControllerEditor(UI::AssetEditorData &assetData);
        void UIBlendSpaceEditor(UI::AssetEditorData &assetData);
        void UITextureEditor(UI::AssetEditorData &assetData);
        void UIMaterialEditor(UI::AssetEditorData &assetData);
        void UITerrainDataEditor(UI::AssetEditorData &assetData);

        void UIScriptableObjectEditor(UI::AssetEditorData &assetData);

        // Contextual Inspector dispatch (called by InspectorPanel when targeting an open asset editor)
        void DrawAssetInspector(UI::AssetEditorData &assetData, bool &outInteracted);

        bool SaveAsset(UI::AssetEditorData &assetData);
        void UICreateAssetPopup();
        void InitializeSceneData(UI::AssetEditorData &assetData);
        std::filesystem::path BuildUniqueAssetPath(const std::filesystem::path &baseDirectory, const std::string &baseName, const std::string &extension) const;

        bool HasFocusedAssetEditor() const;
        bool UndoFocusedAsset();
        bool RedoFocusedAsset();
        CommandHistory *GetFocusedAssetHistory();
        const CommandHistory *GetFocusedAssetHistory() const;
        UI::AssetEditorData *FindAssetEditorData(AssetHandle handle);

        std::vector<UI::AssetEditorData> m_Assets;
        CreateAssetRequest m_CreateRequest;

        SignalToken m_OpenSignalToken   = kInvalidSignalToken;
        SignalToken m_CreateSignalToken = kInvalidSignalToken;

    private:
        bool ShouldUseContextualInspector() const;
        void DrawMaterialInspector(UI::AssetEditorData &assetData);
        void DrawStaticMeshInspector(UI::AssetEditorData &assetData);
        void DrawSkeletalMeshInspector(UI::AssetEditorData &assetData);
        void DrawSkeletonInspector(UI::AssetEditorData &assetData);
        void DrawTextureInspector(UI::AssetEditorData &assetData);
        void DrawSpriteSheetInspector(UI::AssetEditorData &assetData);
        void DrawAnimation2DInspector(UI::AssetEditorData &assetData);
        void DrawAnimatorControllerInspector(UI::AssetEditorData &assetData);
        void DrawMaterial2DInspector(UI::AssetEditorData &assetData);
        void DrawAnimatorController2DInspector(UI::AssetEditorData &assetData);
        void DrawTerrainDataInspector(UI::AssetEditorData &assetData);

        void UpdateAssetUndoTracking(UI::AssetEditorData &assetData);
        AssetHandle m_FocusedAssetHandle = AssetHandle(0);
    };
}

#endif
