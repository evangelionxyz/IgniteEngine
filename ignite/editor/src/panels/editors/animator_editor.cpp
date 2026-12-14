// Copyright (c) 2026 Evangelion Manuhutu

#include "pch.hpp"
#include "animator_editor.hpp"
#include "ext/editor_ui.hpp"
#include "states.hpp"
#include "ignite/animation/skeletal_animation.hpp"
#include "ignite/animation/blend_space.hpp"
#include "ignite/asset/asset_manager.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <format>
#include <ranges>

namespace ignite
{
    namespace
    {
        static std::string BuildUniqueStateName(const Ref<AnimatorController> &animator, const std::string &baseName)
        {
            std::string cleanBase = baseName.empty() ? "State" : baseName;
            auto hasStateName = [&](const std::string &name)
            {
                return animator->states.contains(name);
            };

            if (!hasStateName(cleanBase))
            {
                return cleanBase;
            }

            int suffix = 1;
            while (hasStateName(std::format("{} {}", cleanBase, suffix)))
            {
                ++suffix;
            }

            return std::format("{} {}", cleanBase, suffix);
        }

        static void CreateAnimatorStateFromMotion(const Ref<AnimatorController> &animator, AssetManager *assetManager,
            AnimatorControllerEditorState &ui, AssetHandle motionHandle, const ImVec2 &worldPos)
        {
            if (!animator || !assetManager || motionHandle == AssetHandle(0))
                return;

            const AssetMetaData &metadata = assetManager->GetMetaData(motionHandle);
            AnimState::MotionType type;
            if (metadata.type == AssetType::SkeletalAnimation)
                type = AnimState::MotionType::SkeletalAnimation;
            else if (metadata.type == AssetType::BlendSpace)
                type = AnimState::MotionType::BlendSpace;
            else
                return;

            AnimState state;
            state.name = BuildUniqueStateName(animator, metadata.filepath.stem().string());
            state.SetMotion(type, motionHandle);
            state.editorPos = glm::vec2(worldPos.x, worldPos.y);
            animator->states[state.name] = state;
            ui.selectedState = static_cast<int>(animator->states.size()) - 1;
            ui.selectedStates.clear();
            ui.selectedStates.insert(ui.selectedState);
            ui.anyStateSelected = false;

            if (animator->defaultState.empty())
            {
                animator->defaultState = state.name;
            }

            if (animator->GetSkeletonHandle() == AssetHandle(0))
            {
                if (type == AnimState::MotionType::SkeletalAnimation)
                {
                    Ref<SkeletalAnimation> animation = assetManager->GetAsset<SkeletalAnimation>(motionHandle);
                    if (animation)
                    {
                        animator->SetSkeletonHandle(animation->GetSkeletonHandle());
                    }
                }
                else
                {
                    Ref<BlendSpace> blendSpace = assetManager->GetAsset<BlendSpace>(motionHandle);
                    if (blendSpace)
                    {
                        animator->SetSkeletonHandle(blendSpace->GetSkeletonAssetHandle());
                        
                        // Create blend space X and Y to animator params
                        if (!animator->params.contains(blendSpace->axisXName))
                        {
                            animator->params[blendSpace->axisXName] = {
                                AnimParam{
                                    .name = blendSpace->axisXName,
                                    .floatVal = 0.0f,
                                    .type = AnimParam::Type::Float
                                }
                            };
                        }

						if (!animator->params.contains(blendSpace->axisYName))
						{
							animator->params[blendSpace->axisYName] = {
								AnimParam{
									.name = blendSpace->axisYName,
									.floatVal = 0.0f,
									.type = AnimParam::Type::Float
								}
							};
						}
                    }
                }
            }

            animator->SetDirtyFlag(true);
        }
    }

    bool AnimatorEditor::DrawAnimatorStateCombo(const char *label, const std::unordered_map<std::string, AnimState> &states, std::string &value, bool allowAnyState)
    {
        std::string preview = value.empty() && allowAnyState ? "Any State" : value;
        if (preview.empty())
        {
            preview = states.empty() ? "No States" : states.begin()->first;
        }

        bool changed = false;
        if (ImGui::BeginCombo(label, preview.c_str()))
        {
            if (allowAnyState)
            {
                const bool selected = value.empty();
                if (ImGui::Selectable("Any State", selected))
                {
                    value.clear();
                    changed = true;
                }
                if (selected)
                {
                    ImGui::SetItemDefaultFocus();
                }
            }

            for (const auto &[name, state] : states)
            {
                const bool selected = value == name;
                if (ImGui::Selectable(name.c_str(), selected))
                {
                    value = name;
                    changed = true;
                }

                if (selected)
                {
                    ImGui::SetItemDefaultFocus();
                }
            }

            ImGui::EndCombo();
        }

        return changed;
    }

    bool AnimatorEditor::DrawAnimatorParamCombo(const char *label, const std::unordered_map<std::string, AnimParam> &params, std::string &value)
    {
        const char *preview = value.empty() ? "Select Param" : value.c_str();
        bool changed = false;

        if (ImGui::BeginCombo(label, preview))
        {
            for (const auto &[name, param] : params)
            {
                const bool selected = value == name;
                if (ImGui::Selectable(name.c_str(), selected))
                {
                    value = name;
                    changed = true;
                }

                if (selected)
                {
                    ImGui::SetItemDefaultFocus();
                }
            }

            ImGui::EndCombo();
        }

        return changed;
    }

    void AnimatorEditor::RenameAnimatorStateReferences(const Ref<AnimatorController> &animator, const std::string &oldName, const std::string &newName)
    {
        if (!animator || oldName.empty() || oldName == newName)
        {
            return;
        }

        if (animator->defaultState == oldName)
        {
            animator->defaultState = newName;
        }

        for (auto &transition : animator->transitions)
        {
            if (transition.fromState == oldName)
            {
                transition.fromState = newName;
            }
            if (transition.toState == oldName)
            {
                transition.toState = newName;
            }
        }
    }

    void AnimatorEditor::RemoveAnimatorStateReferences(const Ref<AnimatorController> &animator, const std::string &stateName)
    {
        if (!animator)
        {
            return;
        }

        if (animator->defaultState == stateName)
        {
            animator->defaultState = animator->states.empty() ? std::string {} : animator->states.begin()->first;
        }

        std::erase_if(animator->transitions, [&](const AnimTransition &transition)
        {
            return transition.fromState == stateName || transition.toState == stateName;
        });
    }

    void AnimatorEditor::RemoveAnimatorParamReferences(const Ref<AnimatorController> &animator, const std::string &paramName)
    {
        if (!animator)
        {
            return;
        }

        for (auto &transition : animator->transitions)
        {
            std::erase_if(transition.conditions, [&](const AnimCondition &condition)
            {
                return condition.paramName == paramName;
            });
        }
    }

    void AnimatorEditor::DrawAnimatorControllerLeftPanel(const Ref<AnimatorController> &animator, AssetManager *assetManager, AnimatorControllerEditorState &ui)
    {
        ImGui::Text("Animator Controller");
        ImGui::TextDisabled("%zu states | %zu transitions | %zu params", animator->states.size(), animator->transitions.size(), animator->params.size());
        ImGui::SeparatorText("Controller");

        if (DrawAnimatorStateCombo("Default State##ac_default", animator->states, animator->defaultState))
        {
            animator->SetDirtyFlag(true);
        }

        AssetHandle skeletonHandle = animator->GetSkeletonHandle();
        std::string skeletonLabel = assetManager->GetAssetDisplayName(skeletonHandle);
        if (UI::DrawAssetDropTarget("Skeleton", skeletonLabel.c_str(), { AssetType::Skeleton }, &skeletonHandle, assetManager))
        {
            animator->SetSkeletonHandle(skeletonHandle);
            animator->SetDirtyFlag(true);
        }

        ImGui::SeparatorText("States");
        if (ImGui::Button("+ Add State##ac_state_add", ImVec2(-1.0f, 0.0f)))
        {
            AnimState state;
            state.name = BuildUniqueStateName(animator, std::format("State{}", animator->states.size() + 1));
            const int row = static_cast<int>(animator->states.size()) / 2;
            const int col = static_cast<int>(animator->states.size()) % 2;
            state.editorPos = glm::vec2(60.0f + 220.0f * static_cast<float>(col), 80.0f + 150.0f * static_cast<float>(row));
            animator->states[state.name] = state;
            ui.selectedState = static_cast<int>(animator->states.size()) - 1;
            ui.selectedStates.clear();
            ui.selectedStates.insert(ui.selectedState);
            ui.anyStateSelected = false;
            if (animator->defaultState.empty())
            {
                animator->defaultState = state.name;
            }
            animator->SetDirtyFlag(true);
        }

        ImGui::BeginChild("##ac_state_list", ImVec2(0.0f, 0.0f), ImGuiChildFlags_None);
        int i = 0;
        for (const auto &[name, state] : animator->states)
        {
            std::string label = name.empty() ? std::format("State {}", i + 1) : name;
            if (name == animator->defaultState)
            {
                label += "  [Default]";
            }

            if (ImGui::Selectable(label.c_str(), ui.selectedState == i))
            {
                ui.selectedState = i;
                ui.selectedStates.clear();
                ui.selectedStates.insert(i);
                ui.anyStateSelected = false;
            }

            ImGui::TextDisabled("%s: %s", state.GetMotionType() == AnimState::MotionType::BlendSpace ? "Blend Space" : "Animation",
                assetManager->GetAssetDisplayName(state.GetMotionHandle()).c_str());
            ImGui::Separator();
            ++i;
        }
        ImGui::EndChild();
    }

    void AnimatorEditor::DrawAnimatorControllerGraph(const Ref<AnimatorController> &animator, AssetManager *assetManager, AnimatorControllerEditorState &ui)
    {
        ImGui::Text("State Graph");
        ImGui::TextDisabled("Middle mouse pans, wheel zooms, and dropped animations create states.");
        ImGui::Separator();

        UI::NodeGraphCanvas canvas = UI::NodeGraph::BeginCanvas("##ac_canvas", ui.graphState);
        const ImVec2 nodeSize(180.0f, 72.0f);
        const ImVec2 anyStateNodeSize(180.0f, 72.0f);
        const ImVec2 anyStatePos(ui.anyStateEditorPos.x, ui.anyStateEditorPos.y);
        const ImVec2 anyStateConnectionPos(anyStatePos.x + anyStateNodeSize.x, anyStatePos.y + anyStateNodeSize.y * 0.5f);
        const bool ctrlHeld = ImGui::GetIO().KeyCtrl;

        if (UI::NodeGraph::BeginDropTarget(canvas))
        {
            if (const ImGuiPayload *payload = ImGui::AcceptDragDropPayload(DND_PAYLOAD_CONTENT_BROWSER_ITEM, ImGuiDragDropFlags_AcceptBeforeDelivery))
            {
                if (payload->Data && payload->DataSize == sizeof(AssetHandle) && payload->IsDelivery())
                {
                    const AssetHandle handle = *static_cast<const AssetHandle *>(payload->Data);
                    const AssetType type = assetManager->GetMetaData(handle).type;
                    if (type == AssetType::SkeletalAnimation || type == AssetType::BlendSpace)
                    {
                        const ImVec2 dropWorldPos = UI::NodeGraph::ToWorld(canvas, ImGui::GetIO().MousePos);
                        CreateAnimatorStateFromMotion(animator, assetManager, ui, handle, ImVec2(dropWorldPos.x - nodeSize.x * 0.5f, dropWorldPos.y - nodeSize.y * 0.5f));
                    }
                }
            }

            UI::NodeGraph::EndDropTarget();
        }

        bool anyNodeHovered = false;
        bool anyTransitionGrabHovered = false;

        canvas.drawList->PushClipRect(canvas.screenPos, ImVec2(canvas.screenPos.x + canvas.size.x, canvas.screenPos.y + canvas.size.y), true);

        for (size_t ti = 0; ti < animator->transitions.size(); ++ti)
        {
            const AnimTransition &transition = animator->transitions[ti];
            const AnimState *toState = animator->FindState(transition.toState);
            if (!toState)
            {
                continue;
            }

            ImVec2 fromWorldPos = anyStateConnectionPos;
            if (const AnimState *fromState = animator->FindState(transition.fromState))
            {
                fromWorldPos = ImVec2(fromState->editorPos.x + nodeSize.x, fromState->editorPos.y + nodeSize.y * 0.5f);
            }

            const ImVec2 toWorldPos(toState->editorPos.x, toState->editorPos.y + nodeSize.y * 0.5f);
            const ImU32 color = ui.selectedTransition == static_cast<int>(ti) ? IM_COL32(255, 196, 92, 255) : IM_COL32(126, 170, 255, 220);
            UI::NodeGraph::DrawConnection(canvas, fromWorldPos, toWorldPos, color, ui.selectedTransition == static_cast<int>(ti) ? 3.0f : 2.0f);
        }

        {
            const UI::NodeGraphNode anyStateNode = UI::NodeGraph::BuildNode(canvas, anyStatePos, anyStateNodeSize);
            ImGui::PushID("ac_any_state_node");
            const UI::NodeInteraction anyStateInteraction = UI::NodeGraph::HandleNode(canvas, "##ac_any_state", anyStateNode);
            anyNodeHovered |= anyStateInteraction.hovered;

            if (anyStateInteraction.clicked)
            {
                if (ctrlHeld)
                {
                    ui.anyStateSelected = !ui.anyStateSelected;
                }
                else
                {
                    ui.anyStateSelected = true;
                    ui.selectedState = -1;
                    ui.selectedStates.clear();
                }
            }

            const float anyGrabOffset = 16.0f;
            const UI::NodeGraphNode anyGrabNode = UI::NodeGraph::BuildNode(canvas,
                ImVec2(anyStatePos.x + anyStateNodeSize.x - anyGrabOffset, anyStatePos.y + anyStateNodeSize.y * 0.5f - anyGrabOffset),
                ImVec2(anyGrabOffset * 2.0f, anyGrabOffset * 2.0f));
            const UI::NodeInteraction anyGrabInteraction = UI::NodeGraph::HandleNode(canvas, "##ac_any_transition_grab", anyGrabNode);
            anyTransitionGrabHovered |= anyGrabInteraction.hovered;
            canvas.drawList->AddRectFilled(anyGrabNode.screenMin, anyGrabNode.screenMax,
                anyGrabInteraction.hovered ? IM_COL32(255, 159, 0, 125) : IM_COL32(255, 159, 0, 0),
                20.0f * ui.graphState.zoom);

            if (!ui.draggingTransitionLine && !ui.draggingItem && canvas.hovered && anyGrabInteraction.clicked)
            {
                ui.fromStateName.clear();
                ui.draggingTransitionLine = true;
            }

            if (!ui.draggingTransitionLine && !ui.draggingItem && !ui.boxSelectingStates && canvas.hovered && ui.anyStateSelected && anyStateInteraction.dragging)
            {
                ui.draggingItem = true;
                ui.draggingStateIndices.assign(ui.selectedStates.begin(), ui.selectedStates.end());
            }

            canvas.drawList->AddRectFilled(anyStateNode.screenMin, anyStateNode.screenMax,
                (ui.anyStateSelected || anyStateInteraction.hovered) ? IM_COL32(64, 82, 101, 255) : IM_COL32(44, 52, 64, 255),
                10.0f * ui.graphState.zoom);
            canvas.drawList->AddRect(anyStateNode.screenMin, anyStateNode.screenMax,
                (ui.anyStateSelected || anyStateInteraction.hovered) ? IM_COL32(255, 196, 92, 255) : IM_COL32(126, 170, 255, 220),
                10.0f * ui.graphState.zoom, 0, (ui.anyStateSelected || anyStateInteraction.hovered) ? 2.5f : 1.5f);
            canvas.drawList->AddText(ImVec2(anyStateNode.screenMin.x + 12.0f * ui.graphState.zoom, anyStateNode.screenMin.y + 12.0f * ui.graphState.zoom),
                IM_COL32(235, 239, 245, 255), "Any State");
            canvas.drawList->AddText(ImVec2(anyStateNode.screenMin.x + 12.0f * ui.graphState.zoom, anyStateNode.screenMin.y + 34.0f * ui.graphState.zoom),
                IM_COL32(167, 176, 190, 255), "Transition Source");

            ImGui::PopID();
        }

        int i = 0;
        for (auto &[name, state] : animator->states)
        {
            const UI::NodeGraphNode node = UI::NodeGraph::BuildNode(canvas, ImVec2(state.editorPos.x, state.editorPos.y), nodeSize);

            ImGui::PushID(i);
            const UI::NodeInteraction nodeInteraction = UI::NodeGraph::HandleNode(canvas, "##ac_node", node);
            const bool selected = ui.selectedStates.contains(i);
            const bool itemHovered = nodeInteraction.hovered;
            anyNodeHovered |= itemHovered;

            if (nodeInteraction.clicked)
            {
                if (ctrlHeld)
                {
                    if (selected)
                    {
                        ui.selectedStates.erase(i);
                    }
                    else
                    {
                        ui.selectedStates.insert(i);
                        ui.selectedState = i;
                    }

                    if (ui.selectedStates.empty())
                    {
                        ui.selectedState = -1;
                    }
                }
                else
                {
                    if (!selected)
                    {
                        ui.selectedState = i;
                        ui.selectedStates.clear();
                        ui.selectedStates.insert(i);
                        ui.anyStateSelected = false;
                    }
                    else
                    {
                        ui.selectedState = i;
                    }
                }
            }

            if (ui.draggingTransitionLine)
            {
                if (itemHovered)
                {
                    ui.draggingTransitionEntered = true;
                    if (ui.fromStateName != state.name)
                    {
                        ui.toStateName = state.name;
                    }
                }
                else if (ui.toStateName == state.name)
                {
                    ui.draggingTransitionEntered = false;
                    ui.toStateName.clear();
                }
            }

            if (!ui.draggingTransitionLine && !ui.draggingItem && selected && canvas.hovered && nodeInteraction.dragging)
            {
                ui.draggingItem = true;
                ui.draggingStateIndices.assign(ui.selectedStates.begin(), ui.selectedStates.end());
                if (ui.draggingStateIndices.empty())
                {
                    ui.draggingStateIndices.push_back(i);
                }
            }

            const float grabOffset = 16.0f;
            const UI::NodeGraphNode grabNode = UI::NodeGraph::BuildNode(canvas,
                ImVec2(state.editorPos.x - grabOffset, state.editorPos.y - grabOffset),
                ImVec2(nodeSize.x + grabOffset * 2.0f, nodeSize.y + grabOffset * 2.0f));
            const UI::NodeInteraction grabInteraction = UI::NodeGraph::HandleNode(canvas, "##transition_grab", grabNode);
            anyTransitionGrabHovered |= grabInteraction.hovered;
            canvas.drawList->AddRectFilled(grabNode.screenMin, grabNode.screenMax, grabInteraction.hovered ? IM_COL32(255, 159, 0, 125) : IM_COL32(255, 159, 0, 0),
                20.0f * ui.graphState.zoom);
            if (!ui.draggingTransitionLine && !ui.draggingItem && !itemHovered && grabInteraction.clicked)
            {
                ui.fromStateName = state.name;
                ui.draggingTransitionLine = true;
            }

            const bool isDefault = state.name == animator->defaultState;
            canvas.drawList->AddRectFilled(node.screenMin, node.screenMax, (selected || itemHovered) ? IM_COL32(56, 86, 132, 255) : IM_COL32(38, 46, 57, 255),
                10.0f * ui.graphState.zoom);
            canvas.drawList->AddRect(node.screenMin, node.screenMax, (isDefault || itemHovered) ? IM_COL32(255, 196, 92, 255) : IM_COL32(97, 114, 138, 255),
                10.0f * ui.graphState.zoom, 0, selected ? 2.5f : 1.5f);

            const std::string title = state.name.empty() ? std::format("State {}", i + 1) : state.name;
            canvas.drawList->AddText(ImVec2(node.screenMin.x + 12.0f * ui.graphState.zoom, node.screenMin.y + 12.0f * ui.graphState.zoom), IM_COL32(235, 239, 245, 255), title.c_str());
            canvas.drawList->AddText(ImVec2(node.screenMin.x + 12.0f * ui.graphState.zoom, node.screenMin.y + 34.0f * ui.graphState.zoom), IM_COL32(167, 176, 190, 255), assetManager->GetAssetDisplayName(state.GetMotionHandle()).c_str());
            if (isDefault)
            {
                canvas.drawList->AddText(ImVec2(node.screenMin.x + 12.0f * ui.graphState.zoom, node.screenMin.y + 52.0f * ui.graphState.zoom), IM_COL32(255, 196, 92, 255), "Default");
            }

            ImGui::PopID();
            ++i;
        }

        if (!ui.draggingTransitionLine && !ui.draggingItem && canvas.hovered && !anyNodeHovered && !anyTransitionGrabHovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left))
        {
            ui.boxSelectingStates = true;
            ui.boxSelectStartWorld = UI::NodeGraph::ToWorld(canvas, ImGui::GetIO().MousePos);
            if (!ctrlHeld)
            {
                ui.selectedStates.clear();
                ui.selectedState = -1;
                ui.anyStateSelected = false;
            }
        }

        // Box selection for animator states and "Any State"
        if (ui.boxSelectingStates)
        {
            const ImVec2 currentWorld = UI::NodeGraph::ToWorld(canvas, ImGui::GetIO().MousePos);
            const ImVec2 minWorld(std::min(ui.boxSelectStartWorld.x, currentWorld.x), std::min(ui.boxSelectStartWorld.y, currentWorld.y));
            const ImVec2 maxWorld(std::max(ui.boxSelectStartWorld.x, currentWorld.x), std::max(ui.boxSelectStartWorld.y, currentWorld.y));

            const ImVec2 selectionMin = UI::NodeGraph::ToScreen(canvas, minWorld);
            const ImVec2 selectionMax = UI::NodeGraph::ToScreen(canvas, maxWorld);
            canvas.drawList->AddRectFilled(selectionMin, selectionMax, IM_COL32(80, 130, 255, 30), 4.0f * ui.graphState.zoom);
            canvas.drawList->AddRect(selectionMin, selectionMax, IM_COL32(126, 170, 255, 220), 4.0f * ui.graphState.zoom, 0, 1.5f);

            if (ImGui::IsMouseReleased(ImGuiMouseButton_Left))
            {
                ui.boxSelectingStates = false;

                // Any state
                {
                    const ImVec2 anyMin(anyStatePos.x, anyStatePos.y);
                    const ImVec2 anyMax(anyStatePos.x + anyStateNodeSize.x, anyStatePos.y + anyStateNodeSize.y);
                    const bool overlap = !(anyMax.x < minWorld.x || anyMin.x > maxWorld.x || anyMax.y < minWorld.y || anyMin.y > maxWorld.y);
                    if (overlap)
                    {
                        ui.anyStateSelected = true;
                        ui.selectedState = -1;
                    }
                }

                // Animator states
                int stateIdx = 0;
                for (const auto &[name, state] : animator->states)
                {
                    const ImVec2 stateMin(state.editorPos.x, state.editorPos.y);
                    const ImVec2 stateMax(state.editorPos.x + nodeSize.x, state.editorPos.y + nodeSize.y);
                    const bool overlap = !(stateMax.x < minWorld.x || stateMin.x > maxWorld.x || stateMax.y < minWorld.y || stateMin.y > maxWorld.y);
                    if (overlap)
                    {
                        ui.selectedStates.insert(stateIdx);
                        ui.selectedState = stateIdx;
                    }
                    ++stateIdx;
                }

                if (ui.selectedStates.empty() && !ui.anyStateSelected)
                {
                    ui.selectedState = -1;
                }
            }
        }

        if (ui.draggingItem)
        {
            const ImVec2 deltaWorld(ImGui::GetIO().MouseDelta.x / ui.graphState.zoom, ImGui::GetIO().MouseDelta.y / ui.graphState.zoom);
            if (deltaWorld.x != 0.0f || deltaWorld.y != 0.0f)
            {
                bool movedAny = false;
                for (const int index : ui.draggingStateIndices)
                {
                    if (index >= 0 && index < static_cast<int>(animator->states.size()))
                    {
                        auto stateIt = std::next(animator->states.begin(), index);
                        AnimState &state = stateIt->second;
                        state.editorPos.x += deltaWorld.x;
                        state.editorPos.y += deltaWorld.y;
                        movedAny = true;
                    }
                }

                if (ui.anyStateSelected)
                {
                    ui.anyStateEditorPos.x += deltaWorld.x;
                    ui.anyStateEditorPos.y += deltaWorld.y;
                    movedAny = true;
                }

                if (movedAny)
                {
                    animator->SetDirtyFlag(true);
                }
            }

            if (ImGui::IsMouseReleased(ImGuiMouseButton_Left))
            {
                ui.draggingItem = false;
                ui.draggingStateIndices.clear();
            }
        }

        if (ui.draggingTransitionLine)
        {
            ImVec2 fromWorldPos = anyStateConnectionPos;
            if (const AnimState *fromState = animator->FindState(ui.fromStateName))
            {
                fromWorldPos = ImVec2(fromState->editorPos.x + nodeSize.x, fromState->editorPos.y + nodeSize.y * 0.5f);
            }

            const ImVec2 start = UI::NodeGraph::ToScreen(canvas, fromWorldPos);
            const ImVec2 end = ImGui::GetMousePos();
            const float handleOffset = 70.0f * ui.graphState.zoom;
            canvas.drawList->AddBezierCubic(start, ImVec2(start.x + handleOffset, start.y), ImVec2(end.x - handleOffset, end.y), end, IM_COL32(255, 196, 92, 255), 2.0f);

            if (ImGui::IsMouseClicked(ImGuiMouseButton_Right))
            {
                ui.draggingTransitionLine = false;
                ui.draggingTransitionEntered = false;
                ui.fromStateName.clear();
                ui.toStateName.clear();
            }

            if (ImGui::IsMouseReleased(ImGuiMouseButton_Left))
            {
                ui.draggingTransitionLine = false;
                if (!ui.toStateName.empty())
                {
                    auto it = std::ranges::find_if(animator->transitions, [&](const AnimTransition &transition)
                    {
                        return transition.fromState == ui.fromStateName && transition.toState == ui.toStateName;
                    });
                    if (it == animator->transitions.end())
                    {
                        animator->transitions.push_back({ ui.fromStateName, ui.toStateName });
                        animator->SetDirtyFlag(true);
                    }
                }

                ui.draggingTransitionEntered = false;
                ui.fromStateName.clear();
                ui.toStateName.clear();
            }
        }

        canvas.drawList->PopClipRect();
    }

    void AnimatorEditor::DrawAnimatorControllerInspectorTab(const Ref<AnimatorController> &animator, AssetManager *assetManager, AnimatorControllerEditorState &ui)
    {
        ImGui::SeparatorText("Selected State");
        if (ui.selectedState >= 0 && ui.selectedState < static_cast<int>(animator->states.size()))
        {
            auto stateIt = std::next(animator->states.begin(), ui.selectedState);
            AnimState &state = stateIt->second;
            const std::string oldName = state.name;

            char nameBuffer[256] {};
            std::strncpy(nameBuffer, state.name.c_str(), sizeof(nameBuffer) - 1);
            if (ImGui::InputText("Name##ac_sel_name", nameBuffer, sizeof(nameBuffer)))
            {
                std::string newName = nameBuffer;
                if (newName != oldName && !newName.empty())
                {
                    AnimState stateCopy = state;
                    stateCopy.name = newName;
                    animator->states.erase(stateIt);
                    animator->states[newName] = stateCopy;
                    RenameAnimatorStateReferences(animator, oldName, newName);
                    animator->SetDirtyFlag(true);
                    stateIt = animator->states.find(newName);
                }
            }

            AnimState &currState = stateIt->second;

            AssetHandle motionHandle = currState.GetMotionHandle();
            std::string motionLabel = assetManager->GetAssetDisplayName(motionHandle);
            if (UI::DrawAssetDropTarget("Motion", motionLabel.c_str(), { AssetType::SkeletalAnimation, AssetType::BlendSpace }, &motionHandle, assetManager))
            {
                const AssetType type = assetManager->GetMetaData(motionHandle).type;
                if (type == AssetType::SkeletalAnimation)
                {
                    currState.SetAnimationHandle(motionHandle);
                }
                else if (type == AssetType::BlendSpace)
                {
                    currState.SetBlendSpaceHandle(motionHandle);
                }
                else if (motionHandle == AssetHandle(0))
                {
                    currState.SetMotion(AnimState::MotionType::SkeletalAnimation, AssetHandle(0));
                }
                animator->SetDirtyFlag(true);
            }
            if (ImGui::Button("Make Default##ac_make_default", ImVec2(-1.0f, 0.0f)))
            {
                animator->defaultState = currState.name;
                animator->SetDirtyFlag(true);
            }
            if (ImGui::Button("Delete State##ac_delete_state", ImVec2(-1.0f, 0.0f)))
            {
                const std::string removedState = currState.name;
                animator->states.erase(stateIt);
                RemoveAnimatorStateReferences(animator, removedState);
                ui.selectedTransition = -1;
                ui.selectedState = animator->states.empty() ? -1 : std::min(ui.selectedState, static_cast<int>(animator->states.size()) - 1);
                ui.selectedStates.clear();
                if (ui.selectedState >= 0)
                {
                    ui.selectedStates.insert(ui.selectedState);
                    ui.anyStateSelected = false;
                }
                animator->SetDirtyFlag(true);
            }
        }
        else
        {
            ImGui::TextDisabled("Select a state in the graph or state list.");
        }

        ImGui::SeparatorText("Transitions");
        if (ImGui::Button("+ Add Transition##ac_add_tr", ImVec2(-1.0f, 0.0f)))
        {
            AnimTransition transition;
            if (!animator->states.empty())
            {
                const int fromIndex = std::max(ui.selectedState, 0);
                auto fromIt = std::next(animator->states.begin(), std::min(fromIndex, static_cast<int>(animator->states.size()) - 1));
                transition.fromState = fromIt->second.name;
                if (animator->states.size() > 1)
                {
                    auto firstIt = animator->states.begin();
                    auto secondIt = std::next(firstIt);
                    transition.toState = (transition.fromState == firstIt->second.name) ? secondIt->second.name : firstIt->second.name;
                }
            }
            animator->transitions.push_back(transition);
            ui.selectedTransition = static_cast<int>(animator->transitions.size()) - 1;
            animator->SetDirtyFlag(true);
        }

        ImGui::BeginChild("##ac_tr_list", ImVec2(0.0f, 160.0f), ImGuiChildFlags_Borders);
        for (int i = 0; i < static_cast<int>(animator->transitions.size()); ++i)
        {
            const AnimTransition &transition = animator->transitions[static_cast<size_t>(i)];
            const std::string label = std::format("{} -> {}",
                transition.fromState.empty() ? "Any State" : transition.fromState,
                transition.toState.empty() ? "Unset" : transition.toState);
            if (ImGui::Selectable(label.c_str(), ui.selectedTransition == i))
            {
                ui.selectedTransition = i;
            }
        }
        ImGui::EndChild();

        if (ui.selectedTransition < 0 || ui.selectedTransition >= static_cast<int>(animator->transitions.size()))
        {
            ImGui::TextDisabled("Select a transition to edit its rules.");
            return;
        }

        AnimTransition &transition = animator->transitions[static_cast<size_t>(ui.selectedTransition)];
        ImGui::SeparatorText("Transition Details");
        if (DrawAnimatorStateCombo("From##ac_tr_from", animator->states, transition.fromState, true)) animator->SetDirtyFlag(true);
        if (DrawAnimatorStateCombo("To##ac_tr_to", animator->states, transition.toState)) animator->SetDirtyFlag(true);
        if (ImGui::Checkbox("Has Exit Time##ac_tr_exit", &transition.hasExitTime)) animator->SetDirtyFlag(true);
        if (transition.hasExitTime && ImGui::DragFloat("Exit Time##ac_tr_exit_v", &transition.exitTime, 0.01f, 0.0f, 1.0f)) animator->SetDirtyFlag(true);
        if (ImGui::DragFloat("Transition Duration (s)##ac_tr_dur", &transition.transitionDuration, 0.05f, 0.0f, 10.0f)) animator->SetDirtyFlag(true);
    }

    void AnimatorEditor::DrawAnimatorControllerConditions(const Ref<AnimatorController> &animator, AnimatorControllerEditorState &ui)
    {
        if (ui.selectedTransition < 0 || ui.selectedTransition >= static_cast<int>(animator->transitions.size()))
        {
            return;
        }

        AnimTransition &transition = animator->transitions[static_cast<size_t>(ui.selectedTransition)];
        ImGui::SeparatorText("Conditions");
        for (int ci = 0; ci < static_cast<int>(transition.conditions.size()); ++ci)
        {
            AnimCondition &condition = transition.conditions[static_cast<size_t>(ci)];
            ImGui::PushID(ci);
            if (DrawAnimatorParamCombo("Parameter##ac_cond_param", animator->params, condition.paramName)) animator->SetDirtyFlag(true);

            int opIndex = static_cast<int>(condition.op);
            if (ImGui::Combo("Operator##ac_cond_op", &opIndex, s_ConditionOpNames, IM_ARRAYSIZE(s_ConditionOpNames)))
            {
                condition.op = static_cast<AnimCondition::Op>(opIndex);
                animator->SetDirtyFlag(true);
            }

            if (const AnimParam *param = animator->GetParam(condition.paramName))
            {
                switch (param->type)
                {
                    case AnimParam::Type::Float: if (ImGui::DragFloat("Threshold##ac_cond_f", &condition.floatThreshold, 0.01f)) animator->SetDirtyFlag(true); break;
                    case AnimParam::Type::Int: if (ImGui::DragInt("Threshold##ac_cond_i", &condition.intThreshold)) animator->SetDirtyFlag(true); break;
                    case AnimParam::Type::Bool: if (ImGui::Checkbox("Threshold##ac_cond_b", &condition.boolThreshold)) animator->SetDirtyFlag(true); break;
                    case AnimParam::Type::String:
                    {
                        char buffer[256] {};
                        std::strncpy(buffer, condition.strThreshold.c_str(), sizeof(buffer) - 1);
                        if (ImGui::InputText("Threshold##ac_cond_s", buffer, sizeof(buffer)))
                        {
                            condition.strThreshold = buffer;
                            animator->SetDirtyFlag(true);
                        }
                        break;
                    }
                    default: break;
                }
            }
            else if (ImGui::DragFloat("Threshold##ac_cond_ff", &condition.floatThreshold, 0.01f))
            {
                animator->SetDirtyFlag(true);
            }

            if (ImGui::Button("Remove Condition##ac_cond_remove", ImVec2(-1.0f, 0.0f)))
            {
                transition.conditions.erase(transition.conditions.begin() + ci);
                animator->SetDirtyFlag(true);
                ImGui::PopID();
                break;
            }

            ImGui::Separator();
            ImGui::PopID();
        }

        if (ImGui::Button("+ Add Condition##ac_cond_add", ImVec2(-1.0f, 0.0f)))
        {
            transition.conditions.push_back({});
            animator->SetDirtyFlag(true);
        }
        if (ImGui::Button("Delete Transition##ac_tr_delete", ImVec2(-1.0f, 0.0f)))
        {
            animator->transitions.erase(animator->transitions.begin() + ui.selectedTransition);
            ui.selectedTransition = animator->transitions.empty() ? -1 : std::min(ui.selectedTransition, static_cast<int>(animator->transitions.size()) - 1);
            animator->SetDirtyFlag(true);
        }
    }

    void AnimatorEditor::DrawAnimatorControllerParamsTab(const Ref<AnimatorController> &animator)
    {
        auto addParam = [&](const std::string &baseName, AnimParam::Type type)
        {
            std::string name = baseName;
            int suffix = 1;
            while (animator->params.contains(name))
            {
                name = std::format("{} {}", baseName, suffix++);
            }
            AnimParam param;
            param.name = name;
            param.type = type;
            animator->params[name] = param;
            animator->SetDirtyFlag(true);
        };

        if (ImGui::Button("+ Float##ac_add_float")) {
            addParam("Speed", AnimParam::Type::Float);
        }
        ImGui::SameLine();
        if (ImGui::Button("+ Bool##ac_add_bool")) {
            addParam("IsMoving", AnimParam::Type::Bool);
        }
        ImGui::SameLine();
        if (ImGui::Button("+ Int##ac_add_int")) {
            addParam("StateIndex", AnimParam::Type::Int);
        }
        ImGui::SameLine();
        if (ImGui::Button("+ String##ac_add_str")) {
            addParam("Tag", AnimParam::Type::String);
        }

        int i = 0;
        for (auto it = animator->params.begin(); it != animator->params.end(); )
        {
            AnimParam &param = it->second;
            const std::string oldName = it->first;
            ImGui::PushID(i);
            ImGui::Separator();

            bool paramDeleted = false;
            char nameBuffer[256] {};
            std::strncpy(nameBuffer, param.name.c_str(), sizeof(nameBuffer) - 1);
            if (ImGui::InputText("Name##ac_param_name", nameBuffer, sizeof(nameBuffer)))
            {
                std::string newName = nameBuffer;
                if (newName != oldName && !newName.empty())
                {
                    AnimParam paramCopy = param;
                    paramCopy.name = newName;
                    it = animator->params.erase(it);
                    it = animator->params.insert(it, { newName, paramCopy });
                    animator->SetDirtyFlag(true);
                }
            }

            AnimParam &currParam = it->second;

            int typeIndex = static_cast<int>(currParam.type);
            if (ImGui::Combo("Type##ac_param_type", &typeIndex, s_ParamTypeNames, IM_ARRAYSIZE(s_ParamTypeNames)))
            {
                currParam.type = static_cast<AnimParam::Type>(typeIndex);
                animator->SetDirtyFlag(true);
            }

            switch (currParam.type)
            {
                case AnimParam::Type::Float: if (ImGui::DragFloat("Value##ac_param_f", &currParam.floatVal, 0.01f)) animator->SetDirtyFlag(true); break;
                case AnimParam::Type::Int: if (ImGui::DragInt("Value##ac_param_i", &currParam.intVal)) animator->SetDirtyFlag(true); break;
                case AnimParam::Type::Bool: if (ImGui::Checkbox("Value##ac_param_b", &currParam.boolVal)) animator->SetDirtyFlag(true); break;
                case AnimParam::Type::String:
                {
                    char valueBuffer[256] {};
                    std::strncpy(valueBuffer, currParam.strVal.c_str(), sizeof(valueBuffer) - 1);
                    if (ImGui::InputText("Value##ac_param_s", valueBuffer, sizeof(valueBuffer)))
                    {
                        currParam.strVal = valueBuffer;
                        animator->SetDirtyFlag(true);
                    }
                    break;
                }
                default: break;
            }

            if (ImGui::Button("Delete Parameter##ac_param_delete", ImVec2(-1.0f, 0.0f)))
            {
                const std::string removedParam = currParam.name;
                it = animator->params.erase(it);
                RemoveAnimatorParamReferences(animator, removedParam);
                animator->SetDirtyFlag(true);
                ImGui::PopID();
                paramDeleted = true;
            }

            if (!paramDeleted)
            {
                ImGui::PopID();
                ++it;
            }
            ++i;
        }
    }

    void AnimatorEditor::DrawAnimatorControllerLayersTab(const Ref<AnimatorController> &animator, AssetManager *assetManager)
    {
        if (!animator || !assetManager)
            return;

        if (ImGui::Button("+ Add Layer##ac_add_layer", ImVec2(-1.0f, 0.0f)))
        {
            AnimLayer layer;
            layer.name = std::format("Layer {}", animator->layers.size() + 1);
            animator->layers.push_back(std::move(layer));
            animator->SetDirtyFlag(true);
        }

        for (size_t i = 0; i < animator->layers.size(); )
        {
            AnimLayer &layer = animator->layers[i];
            ImGui::PushID(static_cast<int>(i));
            ImGui::Separator();

            bool removeLayer = false;
            char nameBuf[128] = {};
            std::strncpy(nameBuf, layer.name.c_str(), sizeof(nameBuf) - 1);
            if (ImGui::InputText("Name##layer_name", nameBuf, sizeof(nameBuf)))
            {
                layer.name = nameBuf;
                animator->SetDirtyFlag(true);
            }

            if (ImGui::Checkbox("Enabled##layer_en", &layer.enabled))
                animator->SetDirtyFlag(true);
            ImGui::SameLine();
            if (ImGui::Checkbox("Loop##layer_loop", &layer.loop))
                animator->SetDirtyFlag(true);

            const char *blendModes[] = { "Override", "Additive" };
            int bmIdx = static_cast<int>(layer.blendMode);
            if (ImGui::Combo("Blend Mode##layer_bm", &bmIdx, blendModes, IM_ARRAYSIZE(blendModes)))
            {
                layer.blendMode = static_cast<AnimLayerBlendMode>(bmIdx);
                animator->SetDirtyFlag(true);
            }

            if (ImGui::SliderFloat("Weight##layer_w", &layer.weight, 0.0f, 1.0f))
                animator->SetDirtyFlag(true);

            AssetHandle clipH = layer.clipHandle;
            const std::string clipLabel = (clipH != AssetHandle(0)) ? assetManager->GetAssetDisplayName(clipH) : "Drop Animation Clip";
            if (UI::DrawAssetDropTarget("Clip", clipLabel.c_str(), { AssetType::SkeletalAnimation }, &clipH, assetManager))
            {
                layer.clipHandle = clipH;
                animator->SetDirtyFlag(true);
            }

            ImGui::TextDisabled("Masked Joints: %zu (0 = Full Body)", layer.maskedJoints.size());

            if (ImGui::Button("Remove Layer##layer_rm", ImVec2(-1.0f, 0.0f)))
                removeLayer = true;

            ImGui::PopID();
            if (removeLayer)
            {
                animator->layers.erase(animator->layers.begin() + static_cast<ptrdiff_t>(i));
                animator->SetDirtyFlag(true);
            }
            else
            {
                ++i;
            }
        }
    }
}
