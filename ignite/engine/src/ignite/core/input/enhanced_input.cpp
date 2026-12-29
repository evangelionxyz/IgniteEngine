// Copyright (c) 2026 Evangelion Manuhutu

#include "ignite_pch.hpp"
#include "enhanced_input.hpp"
#include "input_system.hpp"
#include "joystick_codes.hpp"
#include "ignite/asset/asset_manager.hpp"
#include "ignite/graphics/ui/ui_data_model.hpp"
#include "ignite/core/logger.hpp"

#include <SDL3/SDL.h>
#pragma warning(push)
#pragma warning(disable : 4275 4251)
#include <yaml-cpp/yaml.h>
#pragma warning(pop)

#include <algorithm>
#include <cmath>
#include <fstream>

namespace ignite
{
    namespace
    {
        uint64_t MakeSourceKey(InputPhysicalSourceType type, uint32_t code)
        {
            return (static_cast<uint64_t>(type) << 32) | static_cast<uint64_t>(code);
        }

        void EmitModifiers(YAML::Emitter &out, const std::vector<InputModifierDesc> &modifiers)
        {
            out << YAML::Key << "Modifiers" << YAML::Value << YAML::BeginSeq;
            for (const auto &m : modifiers)
            {
                out << YAML::BeginMap;
                out << YAML::Key << "Type" << YAML::Value << static_cast<int>(m.type);
                out << YAML::Key << "RadialDeadZone" << YAML::Value << m.radialDeadZone;
                out << YAML::Key << "LowerThreshold" << YAML::Value << m.lowerThreshold;
                out << YAML::Key << "UpperThreshold" << YAML::Value << m.upperThreshold;
                out << YAML::Key << "NegateX" << YAML::Value << m.negateX;
                out << YAML::Key << "NegateY" << YAML::Value << m.negateY;
                out << YAML::Key << "ScaleX" << YAML::Value << m.scaleX;
                out << YAML::Key << "ScaleY" << YAML::Value << m.scaleY;
                out << YAML::Key << "Exponent" << YAML::Value << m.exponent;
                out << YAML::Key << "SmoothSpeed" << YAML::Value << m.smoothSpeed;
                out << YAML::EndMap;
            }
            out << YAML::EndSeq;
        }

        void ParseModifiers(const YAML::Node &node, std::vector<InputModifierDesc> &out)
        {
            if (!node || !node.IsSequence()) return;
            out.reserve(node.size());
            for (const auto &mn : node)
            {
                InputModifierDesc m;
                if (auto n = mn["Type"]) m.type = static_cast<InputModifierType>(n.as<int>());
                if (auto n = mn["RadialDeadZone"]) m.radialDeadZone = n.as<bool>();
                if (auto n = mn["LowerThreshold"]) m.lowerThreshold = n.as<float>();
                if (auto n = mn["UpperThreshold"]) m.upperThreshold = n.as<float>();
                if (auto n = mn["NegateX"]) m.negateX = n.as<bool>();
                if (auto n = mn["NegateY"]) m.negateY = n.as<bool>();
                if (auto n = mn["ScaleX"]) m.scaleX = n.as<float>();
                if (auto n = mn["ScaleY"]) m.scaleY = n.as<float>();
                if (auto n = mn["Exponent"]) m.exponent = n.as<float>();
                if (auto n = mn["SmoothSpeed"]) m.smoothSpeed = n.as<float>();
                out.push_back(m);
            }
        }

        void EmitTriggers(YAML::Emitter &out, const std::vector<InputTriggerDesc> &triggers)
        {
            out << YAML::Key << "Triggers" << YAML::Value << YAML::BeginSeq;
            for (const auto &t : triggers)
            {
                out << YAML::BeginMap;
                out << YAML::Key << "Type" << YAML::Value << static_cast<int>(t.type);
                out << YAML::Key << "Threshold" << YAML::Value << t.threshold;
                out << YAML::Key << "HoldTime" << YAML::Value << t.holdTime;
                out << YAML::Key << "IsOneShot" << YAML::Value << t.isOneShot;
                out << YAML::Key << "MaxTapTime" << YAML::Value << t.maxTapTime;
                out << YAML::Key << "MaxGapTime" << YAML::Value << t.maxGapTime;
                out << YAML::Key << "ChordActionName" << YAML::Value << t.chordActionName;
                out << YAML::EndMap;
            }
            out << YAML::EndSeq;
        }

        void ParseTriggers(const YAML::Node &node, std::vector<InputTriggerDesc> &out)
        {
            if (!node || !node.IsSequence()) return;
            out.reserve(node.size());
            for (const auto &tn : node)
            {
                InputTriggerDesc t;
                if (auto n = tn["Type"]) t.type = static_cast<InputTriggerType>(n.as<int>());
                if (auto n = tn["Threshold"]) t.threshold = n.as<float>();
                if (auto n = tn["HoldTime"]) t.holdTime = n.as<float>();
                if (auto n = tn["IsOneShot"]) t.isOneShot = n.as<bool>();
                if (auto n = tn["MaxTapTime"]) t.maxTapTime = n.as<float>();
                if (auto n = tn["MaxGapTime"]) t.maxGapTime = n.as<float>();
                if (auto n = tn["ChordActionName"]) t.chordActionName = n.as<std::string>();
                out.push_back(std::move(t));
            }
        }

        std::string SourceGlyphName(InputPhysicalSourceType type, uint32_t code, InputDeviceType device)
        {
            switch (type)
            {
            case InputPhysicalSourceType::Key:
            {
                const char *kName = SDL_GetKeyName(static_cast<SDL_Keycode>(code));
                return (kName && kName[0] != '\0') ? std::string(kName) : ("Key_" + std::to_string(code));
            }
            case InputPhysicalSourceType::MouseButton:
                if (code == 1) return "LMB";
                if (code == 2) return "MMB";
                if (code == 3) return "RMB";
                return "Mouse_" + std::to_string(code);
            case InputPhysicalSourceType::MouseAxisX: return "MouseX";
            case InputPhysicalSourceType::MouseAxisY: return "MouseY";
            case InputPhysicalSourceType::MouseWheel: return "Wheel";
            case InputPhysicalSourceType::GamepadButton:
            {
                const bool isPS = (device == InputDeviceType::PlayStation);
                switch (code)
                {
                case joystick::button::A: return isPS ? "Button_Cross" : "Button_A";
                case joystick::button::B: return isPS ? "Button_Circle" : "Button_B";
                case joystick::button::X: return isPS ? "Button_Square" : "Button_X";
                case joystick::button::Y: return isPS ? "Button_Triangle" : "Button_Y";
                case joystick::button::LEFT_BUMPER: return isPS ? "L1" : "LB";
                case joystick::button::RIGHT_BUMPER: return isPS ? "R1" : "RB";
                case joystick::button::START: return isPS ? "Options" : "Menu";
                case joystick::button::BACK: return isPS ? "Share" : "View";
                default: return "Pad_" + joystick::ButtonToString(static_cast<uint8_t>(code));
                }
            }
            case InputPhysicalSourceType::GamepadAxis:
            {
                const bool isPS = (device == InputDeviceType::PlayStation);
                switch (code)
                {
                case joystick::axis::LEFT_X: return "LS_X";
                case joystick::axis::LEFT_Y: return "LS_Y";
                case joystick::axis::RIGHT_X: return "RS_X";
                case joystick::axis::RIGHT_Y: return "RS_Y";
                case joystick::axis::LEFT_TRIGGER: return isPS ? "L2" : "LT";
                case joystick::axis::RIGHT_TRIGGER: return isPS ? "R2" : "RT";
                default: return "Axis_" + std::to_string(code);
                }
            }
            default:
                return "?";
            }
        }
    }

    // -------------------------------------------------------------------------
    // InputAction
    // -------------------------------------------------------------------------
    Ref<InputAction> InputAction::Create(const std::string &actionName, InputValueType type)
    {
        auto a = CreateRef<InputAction>();
        a->name = actionName;
        a->valueType = type;
        a->SetReadyFlag(true);
        return a;
    }

    bool InputAction::Serialize(const std::filesystem::path &filepath)
    {
        YAML::Emitter out;
        out << YAML::BeginMap;
        out << YAML::Key << "InputAction" << YAML::Value << YAML::BeginMap;
        out << YAML::Key << "Version" << YAML::Value << 1;
        out << YAML::Key << "Name" << YAML::Value << name;
        out << YAML::Key << "ValueType" << YAML::Value << static_cast<int>(valueType);
        out << YAML::Key << "ConsumeInput" << YAML::Value << consumeInput;
        EmitModifiers(out, defaultModifiers);
        EmitTriggers(out, defaultTriggers);
        out << YAML::EndMap;
        out << YAML::EndMap;

        std::ofstream f(filepath);
        if (!f.is_open())
        {
            LOG_ERROR("[InputAction] Failed to write {}", filepath.generic_string());
            return false;
        }
        f << out.c_str();
        SetDirtyFlag(false);
        return true;
    }

    Ref<InputAction> InputAction::Deserialize(const std::filesystem::path &filepath)
    {
        if (!std::filesystem::exists(filepath))
            return nullptr;
        try
        {
            YAML::Node root = YAML::LoadFile(filepath.string());
            YAML::Node node = root["InputAction"];
            if (!node) return nullptr;
            auto a = CreateRef<InputAction>();
            if (auto n = node["Name"]) a->name = n.as<std::string>();
            if (auto n = node["ValueType"]) a->valueType = static_cast<InputValueType>(n.as<int>());
            if (auto n = node["ConsumeInput"]) a->consumeInput = n.as<bool>();
            ParseModifiers(node["Modifiers"], a->defaultModifiers);
            ParseTriggers(node["Triggers"], a->defaultTriggers);
            a->SetDirtyFlag(false);
            a->SetReadyFlag(true);
            return a;
        }
        catch (const YAML::Exception &e)
        {
            LOG_ERROR("[InputAction] YAML error in {}: {}", filepath.generic_string(), e.what());
            return nullptr;
        }
    }

    // -------------------------------------------------------------------------
    // InputMappingContext
    // -------------------------------------------------------------------------
    Ref<InputMappingContext> InputMappingContext::Create(const std::string &contextName)
    {
        auto c = CreateRef<InputMappingContext>();
        c->name = contextName;
        c->SetReadyFlag(true);
        return c;
    }

    bool InputMappingContext::Serialize(const std::filesystem::path &filepath)
    {
        YAML::Emitter out;
        out << YAML::BeginMap;
        out << YAML::Key << "InputMappingContext" << YAML::Value << YAML::BeginMap;
        out << YAML::Key << "Version" << YAML::Value << 1;
        out << YAML::Key << "Name" << YAML::Value << name;
        out << YAML::Key << "Bindings" << YAML::Value << YAML::BeginSeq;
        for (const auto &b : bindings)
        {
            out << YAML::BeginMap;
            out << YAML::Key << "ActionHandle" << YAML::Value << static_cast<uint64_t>(b.actionHandle);
            out << YAML::Key << "ActionName" << YAML::Value << b.actionName;
            out << YAML::Key << "SourceType" << YAML::Value << static_cast<int>(b.sourceType);
            out << YAML::Key << "SourceCode" << YAML::Value << b.sourceCode;
            EmitModifiers(out, b.modifiers);
            EmitTriggers(out, b.triggers);
            out << YAML::EndMap;
        }
        out << YAML::EndSeq;
        out << YAML::EndMap;
        out << YAML::EndMap;

        std::ofstream f(filepath);
        if (!f.is_open())
        {
            LOG_ERROR("[InputMappingContext] Failed to write {}", filepath.generic_string());
            return false;
        }
        f << out.c_str();
        SetDirtyFlag(false);
        return true;
    }

    Ref<InputMappingContext> InputMappingContext::Deserialize(const std::filesystem::path &filepath)
    {
        if (!std::filesystem::exists(filepath))
            return nullptr;
        try
        {
            YAML::Node root = YAML::LoadFile(filepath.string());
            YAML::Node node = root["InputMappingContext"];
            if (!node) return nullptr;
            auto c = CreateRef<InputMappingContext>();
            if (auto n = node["Name"]) c->name = n.as<std::string>();
            if (auto bn = node["Bindings"]; bn && bn.IsSequence())
            {
                c->bindings.reserve(bn.size());
                for (const auto &item : bn)
                {
                    EnhancedInputBinding b;
                    if (auto n = item["ActionHandle"]) b.actionHandle = AssetHandle(n.as<uint64_t>());
                    if (auto n = item["ActionName"]) b.actionName = n.as<std::string>();
                    if (auto n = item["SourceType"]) b.sourceType = static_cast<InputPhysicalSourceType>(n.as<int>());
                    if (auto n = item["SourceCode"]) b.sourceCode = n.as<uint32_t>();
                    ParseModifiers(item["Modifiers"], b.modifiers);
                    ParseTriggers(item["Triggers"], b.triggers);
                    c->bindings.push_back(std::move(b));
                }
            }
            c->SetDirtyFlag(false);
            c->SetReadyFlag(true);
            return c;
        }
        catch (const YAML::Exception &e)
        {
            LOG_ERROR("[InputMappingContext] YAML error in {}: {}", filepath.generic_string(), e.what());
            return nullptr;
        }
    }

    // -------------------------------------------------------------------------
    // EnhancedInputSubsystem
    // -------------------------------------------------------------------------
    const char *EnhancedInputSubsystem::DeviceTypeToString(InputDeviceType device)
    {
        switch (device)
        {
        case InputDeviceType::Xbox: return "xbox";
        case InputDeviceType::PlayStation: return "ps";
        case InputDeviceType::GenericGamepad: return "gamepad";
        case InputDeviceType::KeyboardMouse:
        default: return "kbm";
        }
    }

    glm::vec2 EnhancedInputSubsystem::ApplyModifiers(glm::vec2 value, const std::vector<InputModifierDesc> &modifiers, glm::vec2 &smoothState, float deltaTime)
    {
        for (const auto &m : modifiers)
        {
            switch (m.type)
            {
            case InputModifierType::DeadZone:
            {
                const float lo = std::clamp(m.lowerThreshold, 0.0f, 0.99f);
                const float hi = std::clamp(m.upperThreshold, lo + 0.001f, 1.0f);
                if (m.radialDeadZone)
                {
                    const float len = glm::length(value);
                    if (len <= lo)
                    {
                        value = glm::vec2(0.0f);
                    }
                    else
                    {
                        const float scaled = std::clamp((len - lo) / (hi - lo), 0.0f, 1.0f);
                        value = (value / len) * scaled;
                    }
                }
                else
                {
                    auto rem = [&](float v) -> float
                    {
                        const float a = std::abs(v);
                        if (a <= lo) return 0.0f;
                        const float s = std::clamp((a - lo) / (hi - lo), 0.0f, 1.0f);
                        return v >= 0.0f ? s : -s;
                    };
                    value.x = rem(value.x);
                    value.y = rem(value.y);
                }
                break;
            }
            case InputModifierType::Negate:
                if (m.negateX) value.x = -value.x;
                if (m.negateY) value.y = -value.y;
                break;
            case InputModifierType::SwizzleAxis:
                value = glm::vec2(value.y, value.x);
                break;
            case InputModifierType::Scalar:
                value.x *= m.scaleX;
                value.y *= m.scaleY;
                break;
            case InputModifierType::ResponseCurve:
            {
                const float expVal = std::max(0.01f, m.exponent);
                auto curve = [&](float v) -> float
                {
                    const float sign = v >= 0.0f ? 1.0f : -1.0f;
                    return sign * std::pow(std::abs(v), expVal);
                };
                value.x = curve(value.x);
                value.y = curve(value.y);
                if (m.smoothSpeed > 0.001f && deltaTime > 0.0f)
                {
                    const float alpha = 1.0f - std::exp(-m.smoothSpeed * deltaTime);
                    smoothState += (value - smoothState) * alpha;
                    value = smoothState;
                }
                break;
            }
            }
        }
        return value;
    }

    void EnhancedInputSubsystem::SortContexts()
    {
        std::stable_sort(m_ContextStack.begin(), m_ContextStack.end(), [](const ContextEntry &a, const ContextEntry &b)
        {
            if (a.priority != b.priority)
                return a.priority > b.priority;
            return a.order > b.order;
        });
    }

    void EnhancedInputSubsystem::PushContext(Ref<InputMappingContext> context, int32_t priority)
    {
        if (!context) return;
        const AssetHandle h = context->handle;
        for (auto &e : m_ContextStack)
        {
            if ((h != AssetHandle(0) && e.handle == h) || (e.context && e.context->name == context->name))
            {
                e.context = context;
                e.priority = priority;
                e.order = m_NextOrder++;
                SortContexts();
                return;
            }
        }
        m_ContextStack.push_back(ContextEntry{ std::move(context), h, priority, m_NextOrder++ });
        SortContexts();
    }

    void EnhancedInputSubsystem::PushContextHandle(AssetHandle contextHandle, int32_t priority)
    {
        if (contextHandle == AssetHandle(0)) return;
        if (auto *am = AssetManager::GetInstance())
        {
            if (auto ctx = am->GetAsset<InputMappingContext>(contextHandle))
            {
                ctx->handle = contextHandle;
                PushContext(std::move(ctx), priority);
            }
        }
    }

    void EnhancedInputSubsystem::PopContext(AssetHandle contextHandle)
    {
        if (contextHandle == AssetHandle(0)) return;
        std::erase_if(m_ContextStack, [contextHandle](const ContextEntry &e) { return e.handle == contextHandle; });
    }

    void EnhancedInputSubsystem::PopContextByName(const std::string &contextName)
    {
        std::erase_if(m_ContextStack, [&contextName](const ContextEntry &e) { return e.context && e.context->name == contextName; });
    }

    void EnhancedInputSubsystem::ClearContexts()
    {
        m_ContextStack.clear();
        m_ActionStates.clear();
        m_TriggerStates.clear();
        m_FiredEvents.clear();
    }

    std::string EnhancedInputSubsystem::OverrideKey(const std::string &actionName, size_t bindingIndex) const
    {
        return actionName + "#" + std::to_string(bindingIndex);
    }

    void EnhancedInputSubsystem::ResolveBindingSource(const EnhancedInputBinding &binding, size_t bindingIndex, InputPhysicalSourceType &outType, uint32_t &outCode) const
    {
        const auto it = m_UserOverrides.find(OverrideKey(binding.actionName, bindingIndex));
        if (it != m_UserOverrides.end())
        {
            outType = it->second.sourceType;
            outCode = it->second.sourceCode;
            return;
        }
        outType = binding.sourceType;
        outCode = binding.sourceCode;
    }

    void EnhancedInputSubsystem::Update(float deltaTime, const InputSystem &input)
    {
        InputQuerySnapshot snap;
        snap.activeDevice = input.GetActiveDeviceTypeImpl();
        snap.isKeyDown = [&input](uint32_t kc) { return input.IsKeyPressedImpl(static_cast<KeyCode>(kc)); };
        snap.isMouseButtonDown = [&input](uint8_t mb) { return input.IsMouseButtonPressedImpl(static_cast<MouseCode>(mb)); };
        snap.getMouseDeltaX = [&input]() { return input.GetMouseDeltaImpl().x; };
        snap.getMouseDeltaY = [&input]() { return input.GetMouseDeltaImpl().y; };
        snap.getMouseWheelDelta = [&input]() { return input.GetMouseWheelDeltaImpl(); };
        snap.isGamepadButtonDown = [&input](uint8_t gb) { return input.IsGamepadButtonPressedImpl(gb); };
        snap.getGamepadAxis = [&input](uint8_t ga) { return input.GetGamepadAxisImpl(ga); };
        Evaluate(deltaTime, snap);
    }

    void EnhancedInputSubsystem::Evaluate(float deltaTime, const InputQuerySnapshot &snap)
    {
        m_ActiveDevice = snap.activeDevice;
        m_FiredEvents.clear();

        // Save previous action active states for chord checks before resetting values
        std::unordered_map<std::string, bool> prevActionActive;
        for (const auto &[k, st] : m_ActionStates)
            prevActionActive[k] = st.isActive;

        for (auto &[_, st] : m_ActionStates)
        {
            st.value = glm::vec2(0.0f);
            st.holdProgress = 0.0f;
            st.isActive = false;
        }

        auto *am = AssetManager::GetInstance();
        std::unordered_set<uint64_t> consumedSources;

        for (const auto &entry : m_ContextStack)
        {
            if (!entry.context) continue;
            std::unordered_set<uint64_t> contextConsumed;

            for (size_t bi = 0; bi < entry.context->bindings.size(); ++bi)
            {
                const auto &binding = entry.context->bindings[bi];
                std::string actionName = binding.actionName;
                bool consumeInput = true;
                InputValueType valueType = InputValueType::Digital;
                std::vector<InputModifierDesc> modifiers = binding.modifiers;
                std::vector<InputTriggerDesc> triggers = binding.triggers;

                if (am && binding.actionHandle != AssetHandle(0))
                {
                    if (auto actionAsset = am->GetAsset<InputAction>(binding.actionHandle))
                    {
                        if (actionName.empty()) actionName = actionAsset->name;
                        consumeInput = actionAsset->consumeInput;
                        valueType = actionAsset->valueType;
                        if (modifiers.empty()) modifiers = actionAsset->defaultModifiers;
                        if (triggers.empty()) triggers = actionAsset->defaultTriggers;
                    }
                }
                if (actionName.empty()) continue;

                InputPhysicalSourceType srcType = binding.sourceType;
                uint32_t srcCode = binding.sourceCode;
                ResolveBindingSource(binding, bi, srcType, srcCode);

                const uint64_t srcKey = MakeSourceKey(srcType, srcCode);
                if (consumedSources.contains(srcKey))
                    continue;

                glm::vec2 raw(0.0f);
                switch (srcType)
                {
                case InputPhysicalSourceType::Key:
                    raw.x = (snap.isKeyDown && snap.isKeyDown(srcCode)) ? 1.0f : 0.0f;
                    break;
                case InputPhysicalSourceType::MouseButton:
                    raw.x = (snap.isMouseButtonDown && snap.isMouseButtonDown(static_cast<uint8_t>(srcCode))) ? 1.0f : 0.0f;
                    break;
                case InputPhysicalSourceType::MouseAxisX:
                    raw.x = snap.getMouseDeltaX ? snap.getMouseDeltaX() : 0.0f;
                    break;
                case InputPhysicalSourceType::MouseAxisY:
                    raw.x = snap.getMouseDeltaY ? snap.getMouseDeltaY() : 0.0f;
                    break;
                case InputPhysicalSourceType::MouseWheel:
                    raw.x = snap.getMouseWheelDelta ? snap.getMouseWheelDelta() : 0.0f;
                    break;
                case InputPhysicalSourceType::GamepadButton:
                    raw.x = (snap.isGamepadButtonDown && snap.isGamepadButtonDown(static_cast<uint8_t>(srcCode))) ? 1.0f : 0.0f;
                    break;
                case InputPhysicalSourceType::GamepadAxis:
                    raw.x = snap.getGamepadAxis ? snap.getGamepadAxis(static_cast<uint8_t>(srcCode)) : 0.0f;
                    break;
                }

                const std::string tKey = entry.context->name + ":" + std::to_string(bi) + ":" + actionName;
                TriggerRuntimeState &ts = m_TriggerStates[tKey];

                const glm::vec2 modded = ApplyModifiers(raw, modifiers, ts.smoothedValue, deltaTime);
                const float mag = glm::length(modded);
                const float defaultThresh = triggers.empty() ? 0.5f : std::max(0.001f, triggers.front().threshold);
                const bool isDown = mag >= defaultThresh;

                // Consume physical source for lower-priority contexts if high-priority context owns this binding
                // (consume when down OR if this is a digital key bound by a blocking context like PauseMenu)
                if (consumeInput && (isDown || srcType == InputPhysicalSourceType::Key || srcType == InputPhysicalSourceType::GamepadButton))
                {
                    contextConsumed.insert(srcKey);
                }

                // Evaluate triggers (if none specified, default to Down)
                InputTriggerEvent fired = InputTriggerEvent::None;
                float holdProgress = 0.0f;

                if (triggers.empty())
                {
                    if (isDown) fired = InputTriggerEvent::Triggered;
                    else if (ts.wasDown) fired = InputTriggerEvent::Completed;
                }
                else
                {
                    bool chordOk = true;
                    for (const auto &tr : triggers)
                    {
                        if (tr.type == InputTriggerType::ChordedAction && !tr.chordActionName.empty())
                        {
                            const bool activeNow = (m_ActionStates.contains(tr.chordActionName) && m_ActionStates[tr.chordActionName].isActive)
                                || (prevActionActive.contains(tr.chordActionName) && prevActionActive[tr.chordActionName]);
                            if (!activeNow) chordOk = false;
                        }
                    }

                    for (const auto &tr : triggers)
                    {
                        switch (tr.type)
                        {
                        case InputTriggerType::ChordedAction:
                            break;
                        case InputTriggerType::Down:
                            if (isDown && chordOk) fired = InputTriggerEvent::Triggered;
                            else if (ts.wasDown) fired = InputTriggerEvent::Completed;
                            break;
                        case InputTriggerType::Pressed:
                            if (isDown && !ts.wasDown && chordOk) fired = InputTriggerEvent::Triggered;
                            break;
                        case InputTriggerType::Released:
                            if (!isDown && ts.wasDown && chordOk) fired = InputTriggerEvent::Triggered;
                            break;
                        case InputTriggerType::Hold:
                        {
                            const float ht = std::max(0.01f, tr.holdTime);
                            if (isDown && chordOk)
                            {
                                if (!ts.wasDown)
                                {
                                    ts.elapsedSec = 0.0f;
                                    ts.holdFiredOneShot = false;
                                    fired = InputTriggerEvent::Started;
                                }
                                ts.elapsedSec += deltaTime;
                                holdProgress = std::clamp(ts.elapsedSec / ht, 0.0f, 1.0f);
                                if (ts.elapsedSec >= ht)
                                {
                                    if (!tr.isOneShot || !ts.holdFiredOneShot)
                                    {
                                        fired = InputTriggerEvent::Triggered;
                                        ts.holdFiredOneShot = true;
                                    }
                                }
                            }
                            else if (ts.wasDown)
                            {
                                fired = (ts.elapsedSec >= ht) ? InputTriggerEvent::Completed : InputTriggerEvent::Canceled;
                                ts.elapsedSec = 0.0f;
                                ts.holdFiredOneShot = false;
                            }
                            break;
                        }
                        case InputTriggerType::Tap:
                        {
                            const float maxTap = std::max(0.01f, tr.maxTapTime);
                            if (isDown && chordOk)
                            {
                                if (!ts.wasDown)
                                {
                                    ts.elapsedSec = 0.0f;
                                    ts.tapStarted = true;
                                    fired = InputTriggerEvent::Started;
                                }
                                ts.elapsedSec += deltaTime;
                                if (ts.elapsedSec > maxTap && ts.tapStarted)
                                {
                                    ts.tapStarted = false;
                                    fired = InputTriggerEvent::Canceled;
                                }
                            }
                            else if (ts.wasDown)
                            {
                                if (ts.tapStarted && ts.elapsedSec <= maxTap)
                                    fired = InputTriggerEvent::Triggered;
                                else if (ts.tapStarted)
                                    fired = InputTriggerEvent::Canceled;
                                ts.tapStarted = false;
                                ts.elapsedSec = 0.0f;
                            }
                            break;
                        }
                        case InputTriggerType::DoubleTap:
                        {
                            const float maxGap = std::max(0.01f, tr.maxGapTime);
                            ts.sinceLastTapRelease += deltaTime;
                            if (isDown && !ts.wasDown && chordOk)
                            {
                                if (ts.waitingSecondTap && ts.sinceLastTapRelease <= maxGap)
                                {
                                    fired = InputTriggerEvent::Triggered;
                                    ts.waitingSecondTap = false;
                                }
                                else
                                {
                                    ts.waitingSecondTap = true;
                                    ts.elapsedSec = 0.0f;
                                    fired = InputTriggerEvent::Started;
                                }
                            }
                            else if (!isDown && ts.wasDown)
                            {
                                ts.sinceLastTapRelease = 0.0f;
                            }
                            else if (ts.waitingSecondTap && ts.sinceLastTapRelease > maxGap)
                            {
                                ts.waitingSecondTap = false;
                            }
                            break;
                        }
                        }
                    }
                }

                ts.wasDown = isDown;
                ts.lastEvent = fired;

                ActionRuntimeState &as = m_ActionStates[actionName];
                as.valueType = valueType;
                as.consumeInput = consumeInput;
                as.value += modded;
                as.holdProgress = std::max(as.holdProgress, holdProgress);
                if (fired == InputTriggerEvent::Triggered || (triggers.empty() && isDown))
                    as.isActive = true;

                if (fired != InputTriggerEvent::None)
                {
                    m_FiredEvents.push_back(FiredInputActionEvent{
                        actionName,
                        fired,
                        modded,
                        ts.elapsedSec,
                        holdProgress
                    });
                }
            }

            consumedSources.insert(contextConsumed.begin(), contextConsumed.end());
        }
    }

    std::vector<FiredInputActionEvent> EnhancedInputSubsystem::DrainEvents()
    {
        std::vector<FiredInputActionEvent> out;
        out.swap(m_FiredEvents);
        return out;
    }

    bool EnhancedInputSubsystem::GetBool(const std::string &actionName) const
    {
        auto it = m_ActionStates.find(actionName);
        return it != m_ActionStates.end() && it->second.isActive;
    }

    float EnhancedInputSubsystem::GetAxis1D(const std::string &actionName) const
    {
        auto it = m_ActionStates.find(actionName);
        return it != m_ActionStates.end() ? it->second.value.x : 0.0f;
    }

    glm::vec2 EnhancedInputSubsystem::GetAxis2D(const std::string &actionName) const
    {
        auto it = m_ActionStates.find(actionName);
        return it != m_ActionStates.end() ? it->second.value : glm::vec2(0.0f);
    }

    float EnhancedInputSubsystem::GetHoldProgress(const std::string &actionName) const
    {
        auto it = m_ActionStates.find(actionName);
        return it != m_ActionStates.end() ? it->second.holdProgress : 0.0f;
    }

    void EnhancedInputSubsystem::BeginRebindListen(const std::string &actionName, size_t bindingIndex, RebindCallback callback)
    {
        m_RebindActive = true;
        m_RebindAction = actionName;
        m_RebindBindingIndex = bindingIndex;
        m_RebindCallback = std::move(callback);
    }

    void EnhancedInputSubsystem::CancelRebindListen()
    {
        m_RebindActive = false;
        m_RebindAction.clear();
        m_RebindBindingIndex = 0;
        m_RebindCallback = nullptr;
    }

    bool EnhancedInputSubsystem::SaveUserOverrides(const std::filesystem::path &filepath) const
    {
        YAML::Emitter out;
        out << YAML::BeginMap;
        out << YAML::Key << "UserInputOverrides" << YAML::Value << YAML::BeginSeq;
        for (const auto &[k, v] : m_UserOverrides)
        {
            out << YAML::BeginMap;
            out << YAML::Key << "Key" << YAML::Value << k;
            out << YAML::Key << "SourceType" << YAML::Value << static_cast<int>(v.sourceType);
            out << YAML::Key << "SourceCode" << YAML::Value << v.sourceCode;
            out << YAML::EndMap;
        }
        out << YAML::EndSeq;
        out << YAML::EndMap;

        std::error_code ec;
        if (filepath.has_parent_path())
            std::filesystem::create_directories(filepath.parent_path(), ec);
        std::ofstream f(filepath);
        if (!f.is_open()) return false;
        f << out.c_str();
        return true;
    }

    bool EnhancedInputSubsystem::LoadUserOverrides(const std::filesystem::path &filepath)
    {
        if (!std::filesystem::exists(filepath)) return false;
        try
        {
            YAML::Node root = YAML::LoadFile(filepath.string());
            auto seq = root["UserInputOverrides"];
            if (!seq || !seq.IsSequence()) return false;
            m_UserOverrides.clear();
            for (const auto &item : seq)
            {
                std::string k = item["Key"].as<std::string>("");
                if (k.empty()) continue;
                BindingOverride ov;
                ov.sourceType = static_cast<InputPhysicalSourceType>(item["SourceType"].as<int>(0));
                ov.sourceCode = item["SourceCode"].as<uint32_t>(0);
                m_UserOverrides[k] = ov;
            }
            return true;
        }
        catch (...)
        {
            return false;
        }
    }

    std::string EnhancedInputSubsystem::GetGlyphForAction(const std::string &actionName, InputDeviceType device) const
    {
        const bool wantPad = (device != InputDeviceType::KeyboardMouse);
        std::string fallback;
        for (const auto &entry : m_ContextStack)
        {
            if (!entry.context) continue;
            for (size_t bi = 0; bi < entry.context->bindings.size(); ++bi)
            {
                const auto &b = entry.context->bindings[bi];
                if (b.actionName != actionName) continue;
                InputPhysicalSourceType st;
                uint32_t code;
                ResolveBindingSource(b, bi, st, code);
                const bool isPad = (st == InputPhysicalSourceType::GamepadButton || st == InputPhysicalSourceType::GamepadAxis);
                if (isPad == wantPad)
                    return SourceGlyphName(st, code, device);
                if (fallback.empty())
                    fallback = SourceGlyphName(st, code, device);
            }
        }
        return fallback;
    }

    std::vector<std::string> EnhancedInputSubsystem::GetBoundActionNames() const
    {
        std::vector<std::string> out;
        std::unordered_set<std::string> seen;
        for (const auto &entry : m_ContextStack)
        {
            if (!entry.context) continue;
            for (const auto &b : entry.context->bindings)
            {
                if (!b.actionName.empty() && seen.insert(b.actionName).second)
                    out.push_back(b.actionName);
            }
        }
        return out;
    }

    void EnhancedInputSubsystem::PublishToDataModel(UIDataModelManager &models) const
    {
        models.SetString("input", "device", DeviceTypeToString(m_ActiveDevice));
        std::unordered_set<std::string> seen;
        for (const auto &entry : m_ContextStack)
        {
            if (!entry.context) continue;
            for (const auto &b : entry.context->bindings)
            {
                if (b.actionName.empty() || !seen.insert(b.actionName).second)
                    continue;
                models.SetString("input", "glyph_" + b.actionName, GetGlyphForAction(b.actionName, m_ActiveDevice));
            }
        }
    }
}
