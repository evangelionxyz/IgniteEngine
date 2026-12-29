// Copyright (c) 2026 Evangelion Manuhutu

#pragma once
#ifndef IGN_ENHANCED_INPUT_HPP
#define IGN_ENHANCED_INPUT_HPP

#include "ignite/asset/asset.hpp"
#include "ignite/core/base.hpp"

#include <glm/vec2.hpp>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace ignite
{
    class InputSystem;
    class UIDataModelManager;

    enum class InputDeviceType : uint8_t
    {
        KeyboardMouse = 0,
        Xbox = 1,
        PlayStation = 2,
        GenericGamepad = 3
    };

    enum class InputValueType : uint8_t
    {
        Digital = 0,
        Axis1D = 1,
        Axis2D = 2
    };

    enum class InputPhysicalSourceType : uint8_t
    {
        Key = 0,
        MouseButton = 1,
        MouseAxisX = 2,
        MouseAxisY = 3,
        MouseWheel = 4,
        GamepadButton = 5,
        GamepadAxis = 6
    };

    enum class InputModifierType : uint8_t
    {
        DeadZone = 0,
        Negate = 1,
        SwizzleAxis = 2,
        Scalar = 3,
        ResponseCurve = 4
    };

    enum class InputTriggerType : uint8_t
    {
        Down = 0,
        Pressed = 1,
        Released = 2,
        Hold = 3,
        Tap = 4,
        DoubleTap = 5,
        ChordedAction = 6
    };

    enum class InputTriggerEvent : uint8_t
    {
        None = 0,
        Started = 1,
        Triggered = 2,
        Completed = 3,
        Canceled = 4
    };

    struct InputModifierDesc
    {
        InputModifierType type = InputModifierType::DeadZone;
        bool radialDeadZone = true;
        float lowerThreshold = 0.15f;
        float upperThreshold = 1.0f;
        bool negateX = false;
        bool negateY = false;
        float scaleX = 1.0f;
        float scaleY = 1.0f;
        float exponent = 1.0f;
        float smoothSpeed = 0.0f; // 0 = immediate
    };

    struct InputTriggerDesc
    {
        InputTriggerType type = InputTriggerType::Down;
        float threshold = 0.5f;
        float holdTime = 0.35f;
        bool isOneShot = true;
        float maxTapTime = 0.22f;
        float maxGapTime = 0.30f;
        std::string chordActionName;
    };

    struct EnhancedInputBinding
    {
        AssetHandle actionHandle = AssetHandle(0);
        std::string actionName;
        InputPhysicalSourceType sourceType = InputPhysicalSourceType::Key;
        uint32_t sourceCode = 0; // KeyCode / MouseCode / GamepadButton / GamepadAxis
        std::vector<InputModifierDesc> modifiers;
        std::vector<InputTriggerDesc> triggers;
    };

    class IGN_API InputAction : public Asset
    {
    public:
        std::string name = "Action";
        InputValueType valueType = InputValueType::Digital;
        bool consumeInput = true;
        std::vector<InputModifierDesc> defaultModifiers;
        std::vector<InputTriggerDesc> defaultTriggers;

        virtual bool Serialize(const std::filesystem::path &filepath) override;
        static Ref<InputAction> Deserialize(const std::filesystem::path &filepath);

        static Ref<InputAction> Create(const std::string &actionName = "Action", InputValueType type = InputValueType::Digital);
        static AssetType GetStaticType() { return AssetType::InputAction; }
        virtual AssetType GetAssetType() override { return GetStaticType(); }
    };

    class IGN_API InputMappingContext : public Asset
    {
    public:
        std::string name = "Context";
        std::vector<EnhancedInputBinding> bindings;

        virtual bool Serialize(const std::filesystem::path &filepath) override;
        static Ref<InputMappingContext> Deserialize(const std::filesystem::path &filepath);

        static Ref<InputMappingContext> Create(const std::string &contextName = "Context");
        static AssetType GetStaticType() { return AssetType::InputMappingContext; }
        virtual AssetType GetAssetType() override { return GetStaticType(); }

        virtual void CollectDependencies(std::vector<AssetHandle> &outDeps) const override
        {
            for (const auto &b : bindings)
            {
                if (b.actionHandle != AssetHandle(0))
                    outDeps.push_back(b.actionHandle);
            }
        }
    };

    struct FiredInputActionEvent
    {
        std::string actionName;
        InputTriggerEvent eventType = InputTriggerEvent::None;
        glm::vec2 value{ 0.0f };
        float elapsedSec = 0.0f;
        float holdProgress = 0.0f;
    };

    struct InputQuerySnapshot
    {
        std::function<bool(uint32_t)> isKeyDown;
        std::function<bool(uint8_t)> isMouseButtonDown;
        std::function<float()> getMouseDeltaX;
        std::function<float()> getMouseDeltaY;
        std::function<float()> getMouseWheelDelta;
        std::function<bool(uint8_t)> isGamepadButtonDown;
        std::function<float(uint8_t)> getGamepadAxis;
        InputDeviceType activeDevice = InputDeviceType::KeyboardMouse;
    };

    class IGN_API EnhancedInputSubsystem
    {
    public:
        using RebindCallback = std::function<void(const std::string &actionName, size_t bindingIndex, InputPhysicalSourceType newType, uint32_t newCode)>;

        void PushContext(Ref<InputMappingContext> context, int32_t priority = 0);
        void PushContextHandle(AssetHandle contextHandle, int32_t priority = 0);
        void PopContext(AssetHandle contextHandle);
        void PopContextByName(const std::string &contextName);
        void ClearContexts();
        size_t GetActiveContextCount() const { return m_ContextStack.size(); }

        void Update(float deltaTime, const InputSystem &input);
        void Evaluate(float deltaTime, const InputQuerySnapshot &snap);

        std::vector<FiredInputActionEvent> DrainEvents();

        bool GetBool(const std::string &actionName) const;
        float GetAxis1D(const std::string &actionName) const;
        glm::vec2 GetAxis2D(const std::string &actionName) const;
        float GetHoldProgress(const std::string &actionName) const;
        InputDeviceType GetActiveDeviceType() const { return m_ActiveDevice; }

        void BeginRebindListen(const std::string &actionName, size_t bindingIndex, RebindCallback callback = nullptr);
        void CancelRebindListen();
        bool IsRebindListening() const { return m_RebindActive; }
        bool SaveUserOverrides(const std::filesystem::path &filepath) const;
        bool LoadUserOverrides(const std::filesystem::path &filepath);

        void PublishToDataModel(UIDataModelManager &models) const;
        std::string GetGlyphForAction(const std::string &actionName, InputDeviceType device) const;
        std::vector<std::string> GetBoundActionNames() const;

        static glm::vec2 ApplyModifiers(glm::vec2 rawValue, const std::vector<InputModifierDesc> &modifiers, glm::vec2 &smoothState, float deltaTime);
        static const char *DeviceTypeToString(InputDeviceType device);

    private:
        struct ContextEntry
        {
            Ref<InputMappingContext> context;
            AssetHandle handle = AssetHandle(0);
            int32_t priority = 0;
            uint64_t order = 0;
        };

        struct ActionRuntimeState
        {
            glm::vec2 value{ 0.0f };
            float holdProgress = 0.0f;
            bool isActive = false;
            InputValueType valueType = InputValueType::Digital;
            bool consumeInput = true;
        };

        struct TriggerRuntimeState
        {
            bool wasDown = false;
            bool holdFiredOneShot = false;
            float elapsedSec = 0.0f;
            float sinceLastTapRelease = 999.0f;
            bool waitingSecondTap = false;
            bool tapStarted = false;
            glm::vec2 smoothedValue{ 0.0f };
            InputTriggerEvent lastEvent = InputTriggerEvent::None;
        };

        struct BindingOverride
        {
            InputPhysicalSourceType sourceType = InputPhysicalSourceType::Key;
            uint32_t sourceCode = 0;
        };

        void SortContexts();
        std::string OverrideKey(const std::string &actionName, size_t bindingIndex) const;
        void ResolveBindingSource(const EnhancedInputBinding &binding, size_t bindingIndex, InputPhysicalSourceType &outType, uint32_t &outCode) const;

        std::vector<ContextEntry> m_ContextStack;
        uint64_t m_NextOrder = 1;
        InputDeviceType m_ActiveDevice = InputDeviceType::KeyboardMouse;

        std::unordered_map<std::string, ActionRuntimeState> m_ActionStates;
        std::unordered_map<std::string, TriggerRuntimeState> m_TriggerStates;
        std::vector<FiredInputActionEvent> m_FiredEvents;

        std::unordered_map<std::string, BindingOverride> m_UserOverrides;
        bool m_RebindActive = false;
        std::string m_RebindAction;
        size_t m_RebindBindingIndex = 0;
        RebindCallback m_RebindCallback;
        std::unordered_map<std::string, uint32_t> m_RebindBaseline;
    };
}

#endif
