// Copyright (c) 2026 Evangelion Manuhutu

#include "ignite_pch.hpp"

#include "input_system.hpp"
#include "ignite/graphics/ui/game_ui_system.hpp"
#include "ignite/graphics/window.hpp"
#include "ignite/scene/scene.hpp"
#include "ignite/core/logger.hpp"

#include "ignite/project/input_mapping.hpp"

#include <SDL3/SDL.h>
#include <unordered_set>

namespace ignite
{
    namespace
    {
        // Preserves single-frame fast key taps (press + release before the next engine tick)
        // so polling scripts (e.g. ESC pause toggle) observe the key for at least one tick.
        std::unordered_map<const InputSystem *, std::unordered_set<KeyCode>> s_KeysPressedThisFrame;
        std::unordered_map<const InputSystem *, std::unordered_set<KeyCode>> s_DeferredKeyReleases;

        static bool IsWindowVisibleForCursorControl(Window *window)
        {
            if (!window || !window->GetWindowHandle())
                return false;
            const SDL_WindowFlags flags = SDL_GetWindowFlags(window->GetWindowHandle());
            return (flags & SDL_WINDOW_HIDDEN) == 0;
        }
    }
    InputSystem* InputSystem::s_ActiveSystem = nullptr;
    Window* InputSystem::s_Window = nullptr;
    static bool s_SyntheticMouseOverride = false;
    static glm::vec2 s_SyntheticMousePos = { 0.0f, 0.0f };
    static bool s_GameplayInputEnabled = true;

    void InputSystem::SetGameplayInputEnabled(bool enabled)
    {
        s_GameplayInputEnabled = enabled;
    }

    bool InputSystem::IsGameplayInputEnabled()
    {
        return s_GameplayInputEnabled;
    }

    void InputSystem::Init()
    {
        if (!s_ActiveSystem)
        {
            s_ActiveSystem = this;
        }
    }

    void InputSystem::Shutdown()
    {
        if (m_ActiveGamepad)
        {
            SDL_CloseGamepad(static_cast<SDL_Gamepad *>(m_ActiveGamepad));
            m_ActiveGamepad = nullptr;
        }
        s_KeysPressedThisFrame.erase(this);
        s_DeferredKeyReleases.erase(this);
        if (s_ActiveSystem == this)
        {
            s_ActiveSystem = nullptr;
        }
    }

    bool InputSystem::IsKeyPressed(KeyCode keycode)
    {
        if (s_ActiveSystem)
        {
            return s_ActiveSystem->IsKeyPressedImpl(keycode);
        }
        return false;
    }

    bool InputSystem::IsModifierPressed(KeyModCode modcode)
    {
        if (s_ActiveSystem)
        {
            return s_ActiveSystem->IsModifierPressedImpl(modcode);
        }
        return false;
    }

    bool InputSystem::IsMouseButtonPressed(MouseCode button)
    {
        if (s_ActiveSystem)
        {
            return s_ActiveSystem->IsMouseButtonPressedImpl(button);
        }
        return false;
    }

    bool InputSystem::WasKeyPressedThisFrame(KeyCode keycode)
    {
        return s_ActiveSystem && s_ActiveSystem->WasKeyPressedThisFrameImpl(keycode);
    }

    bool InputSystem::WasKeyReleasedThisFrame(KeyCode keycode)
    {
        return s_ActiveSystem && s_ActiveSystem->WasKeyReleasedThisFrameImpl(keycode);
    }

    bool InputSystem::WasMouseButtonPressedThisFrame(MouseCode button)
    {
        return s_ActiveSystem && s_ActiveSystem->WasMouseButtonPressedThisFrameImpl(button);
    }

    bool InputSystem::WasMouseButtonReleasedThisFrame(MouseCode button)
    {
        return s_ActiveSystem && s_ActiveSystem->WasMouseButtonReleasedThisFrameImpl(button);
    }

    float InputSystem::GetMouseWheelDelta()
    {
        return s_ActiveSystem ? s_ActiveSystem->GetMouseWheelDeltaImpl() : 0.0f;
    }

    bool InputSystem::IsGamepadButtonPressed(uint8_t button)
    {
        return s_ActiveSystem && s_ActiveSystem->IsGamepadButtonPressedImpl(button);
    }

    float InputSystem::GetGamepadAxis(uint8_t axis)
    {
        return s_ActiveSystem ? s_ActiveSystem->GetGamepadAxisImpl(axis) : 0.0f;
    }

    InputDeviceType InputSystem::GetActiveDeviceType()
    {
        return s_ActiveSystem ? s_ActiveSystem->GetActiveDeviceTypeImpl() : InputDeviceType::KeyboardMouse;
    }

    bool InputSystem::SetGamepadRumble(float lowFreq, float highFreq, uint32_t durationMs)
    {
        return s_ActiveSystem && s_ActiveSystem->SetGamepadRumbleImpl(lowFreq, highFreq, durationMs);
    }

    EnhancedInputSubsystem &InputSystem::GetEnhancedInput()
    {
        static EnhancedInputSubsystem s_Fallback;
        return s_ActiveSystem ? s_ActiveSystem->GetEnhancedInputImpl() : s_Fallback;
    }

    bool InputSystem::WasKeyPressedThisFrameImpl(KeyCode keycode) const
    {
        if (!s_GameplayInputEnabled) return false;
        return m_KeysDownThisFrame.contains(keycode);
    }

    bool InputSystem::WasKeyReleasedThisFrameImpl(KeyCode keycode) const
    {
        if (!s_GameplayInputEnabled) return false;
        return m_KeysUpThisFrame.contains(keycode);
    }

    bool InputSystem::WasMouseButtonPressedThisFrameImpl(MouseCode button) const
    {
        if (!s_GameplayInputEnabled) return false;
        return m_MouseDownThisFrame.contains(button);
    }

    bool InputSystem::WasMouseButtonReleasedThisFrameImpl(MouseCode button) const
    {
        if (!s_GameplayInputEnabled) return false;
        return m_MouseUpThisFrame.contains(button);
    }

    bool InputSystem::IsGamepadButtonPressedImpl(uint8_t button) const
    {
        if (!s_GameplayInputEnabled) return false;
        auto it = m_JoystickButtonState.find(button);
        return it != m_JoystickButtonState.end() && it->second;
    }

    float InputSystem::GetGamepadAxisImpl(uint8_t axis) const
    {
        if (!s_GameplayInputEnabled) return 0.0f;
        auto it = m_GamepadAxisState.find(axis);
        return it != m_GamepadAxisState.end() ? it->second : 0.0f;
    }

    bool InputSystem::SetGamepadRumbleImpl(float lowFreq, float highFreq, uint32_t durationMs)
    {
        if (!m_ActiveGamepad) return false;
        SDL_Gamepad *gp = static_cast<SDL_Gamepad *>(m_ActiveGamepad);
        const Uint16 lo = static_cast<Uint16>(std::clamp(lowFreq, 0.0f, 1.0f) * 65535.0f);
        const Uint16 hi = static_cast<Uint16>(std::clamp(highFreq, 0.0f, 1.0f) * 65535.0f);
        return SDL_RumbleGamepad(gp, lo, hi, durationMs);
    }

    glm::ivec2 InputSystem::GetMousePosition()
    {
        if (s_ActiveSystem)
        {
            return s_ActiveSystem->GetMousePositionImpl();
        }
        return glm::ivec2(0);
    }

    glm::vec2 InputSystem::GetMousePositionFloat()
    {
        if (s_ActiveSystem)
        {
            return s_ActiveSystem->GetMousePositionFloatImpl();
        }
        return glm::vec2(0.0f);
    }

    glm::vec2 InputSystem::GetMouseDelta()
    {
        if (s_ActiveSystem)
        {
            return s_ActiveSystem->m_MouseDelta;
        }
        return glm::vec2(0.0f);
    }

    bool InputSystem::IsRelativeDragActive()
    {
        return s_ActiveSystem && s_ActiveSystem->m_RelativeDragActive;
    }

    bool InputSystem::IsActionPressed(const std::string &actionName)
    {
        if (s_ActiveSystem)
        {
            return s_ActiveSystem->IsActionPressedImpl(actionName);
        }
        return false;
    }

    void InputSystem::SetInputMapping(Ref<InputMapping> mapping)
    {
        if (s_ActiveSystem)
        {
            s_ActiveSystem->SetInputMappingImpl(mapping);
        }
    }

    glm::vec2 InputSystem::GetGameplayMousePosition()
    {
        if (s_SyntheticMouseOverride)
        {
            return s_SyntheticMousePos;
        }
        if (auto* gameSystem = dynamic_cast<GameInputSystem*>(s_ActiveSystem))
        {
            return gameSystem->GetGameplayMousePosition();
        }
        return glm::vec2(0.0f);
    }

    void InputSystem::SetGameplayMousePosition(float x, float y, bool enabled)
    {
        if (auto* gameSystem = dynamic_cast<GameInputSystem*>(s_ActiveSystem))
        {
            gameSystem->SetGameplayMousePosition(x, y, enabled);
        }
    }

    bool InputSystem::IsGameplayMousePositionEnabled()
    {
        if (s_SyntheticMouseOverride)
        {
            return true;
        }
        if (auto* gameSystem = dynamic_cast<GameInputSystem*>(s_ActiveSystem))
        {
            return gameSystem->IsGameplayMousePositionEnabled();
        }
        return false;
    }

    void InputSystem::SetSyntheticMouseOverride(bool enabled, float x, float y)
    {
        s_SyntheticMouseOverride = enabled;
        s_SyntheticMousePos = { x, y };
        if (enabled)
        {
            SetGameplayMousePosition(x, y, true);
            if (s_ActiveSystem)
            {
                s_ActiveSystem->SetMousePosition(static_cast<int>(x), static_cast<int>(y));
            }
        }
    }

    bool InputSystem::IsSyntheticMouseOverrideActive()
    {
        return s_SyntheticMouseOverride;
    }

    void InputSystem::SetActiveSystem(InputSystem* system)
    {
        s_ActiveSystem = system;
    }

    void InputSystem::SetWindow(Window* win)
    {
        s_Window = win;
    }

    Window* InputSystem::GetWindow()
    {
        return s_Window;
    }

    void InputSystem::SetMouseToCenter()
    {
        if (s_Window && IsWindowVisibleForCursorControl(s_Window))
        {
            const auto size = s_Window->GetSize();
            SDL_WarpMouseInWindow(s_Window->GetWindowHandle(), size.x / 2.0f, size.y / 2.0f);
            if (s_ActiveSystem)
            {
                s_ActiveSystem->SetMousePosition(size.x / 2, size.y / 2);
            }
        }
    }

    void InputSystem::SetCursorMode(CursorMode mode)
    {
        if (s_ActiveSystem)
        {
            s_ActiveSystem->SetCursorModeImpl(mode);
        }
    }

    CursorMode InputSystem::GetCursorMode()
    {
        if (s_ActiveSystem)
        {
            return s_ActiveSystem->m_CursorMode;
        }
        return CursorMode::Normal;
    }

    CursorMode InputSystem::GetRequestedCursorMode()
    {
        if (s_ActiveSystem)
        {
            return s_ActiveSystem->m_RequestedCursorMode;
        }
        return CursorMode::Normal;
    }

    void InputSystem::SetCursorForceUnlocked(bool forceUnlocked)
    {
        if (s_ActiveSystem)
        {
            s_ActiveSystem->SetCursorForceUnlockedImpl(forceUnlocked);
        }
    }

    bool InputSystem::IsCursorForceUnlocked()
    {
        if (s_ActiveSystem)
        {
            return s_ActiveSystem->m_CursorForceUnlocked;
        }
        return false;
    }

    void InputSystem::ResetCursorState()
    {
        if (s_ActiveSystem)
        {
            s_ActiveSystem->ResetCursorStateImpl();
        }
        else if (s_Window)
        {
            SDL_SetWindowRelativeMouseMode(s_Window->GetWindowHandle(), false);
            SDL_CaptureMouse(false);
            SDL_ShowCursor();
        }
    }

    bool InputSystem::IsKeyPressedImpl(KeyCode keycode) const
    {
        auto it = m_KeyState.find(keycode);
        if (it != m_KeyState.end())
        {
            return it->second;
        }
        return false;
    }

    bool InputSystem::IsModifierPressedImpl(KeyModCode modcode) const
    {
        auto it = m_ModifierState.find(modcode);
        if (it != m_ModifierState.end())
        {
            return it->second;
        }
        return false;
    }

    bool InputSystem::IsMouseButtonPressedImpl(MouseCode button) const
    {
        auto it = m_MouseButtonState.find(button);
        if (it != m_MouseButtonState.end())
        {
            return it->second;
        }
        return false;
    }

    bool InputSystem::IsActionPressedImpl(const std::string &actionName) const
    {
        auto it = m_ActionPressCounts.find(actionName);
        if (it != m_ActionPressCounts.end())
        {
            return it->second > 0;
        }
        return false;
    }

    void InputSystem::SetInputMappingImpl(Ref<InputMapping> mapping)
    {
        m_InputMapping = mapping;
        m_ActionPressCounts.clear();
        if (m_InputMapping)
        {
            for (const auto &[key, action] : m_InputMapping->m_KeyMappings)
            {
                if (IsKeyPressedImpl(key))
                {
                    m_ActionPressCounts[action]++;
                }
            }
            for (const auto &[button, action] : m_InputMapping->m_MouseMappings)
            {
                if (IsMouseButtonPressedImpl(button))
                {
                    m_ActionPressCounts[action]++;
                }
            }
            for (const auto &[button, action] : m_InputMapping->m_JoystickMappings)
            {
                auto it = m_JoystickButtonState.find(button);
                if (it != m_JoystickButtonState.end() && it->second)
                {
                    m_ActionPressCounts[action]++;
                }
            }
        }
    }

    void InputSystem::UpdateActionStateOnKey(KeyCode key, bool pressed)
    {
        if (!m_InputMapping) return;
        auto it = m_InputMapping->m_KeyMappings.find(key);
        if (it != m_InputMapping->m_KeyMappings.end())
        {
            const std::string &action = it->second;
            if (pressed)
            {
                m_ActionPressCounts[action]++;
            }
            else
            {
                m_ActionPressCounts[action] = std::max(0, m_ActionPressCounts[action] - 1);
            }
        }
    }

    void InputSystem::UpdateActionStateOnMouseButton(MouseCode button, bool pressed)
    {
        if (!m_InputMapping) return;
        auto it = m_InputMapping->m_MouseMappings.find(button);
        if (it != m_InputMapping->m_MouseMappings.end())
        {
            const std::string &action = it->second;
            if (pressed)
            {
                m_ActionPressCounts[action]++;
            }
            else
            {
                m_ActionPressCounts[action] = std::max(0, m_ActionPressCounts[action] - 1);
            }
        }
    }

    void InputSystem::UpdateActionStateOnJoystickButton(uint8_t button, bool pressed)
    {
        if (!m_InputMapping) return;
        auto it = m_InputMapping->m_JoystickMappings.find(button);
        if (it != m_InputMapping->m_JoystickMappings.end())
        {
            const std::string &action = it->second;
            if (pressed)
            {
                m_ActionPressCounts[action]++;
            }
            else
            {
                m_ActionPressCounts[action] = std::max(0, m_ActionPressCounts[action] - 1);
            }
        }
    }

    void InputSystem::SetJoystickButton(uint8_t button, bool pressed)
    {
        bool wasPressed = m_JoystickButtonState[button];
        if (wasPressed != pressed)
        {
            m_JoystickButtonState[button] = pressed;
            UpdateActionStateOnJoystickButton(button, pressed);
        }
    }

    void InputSystem::AddMouseWheelDelta(float dy)
    {
        m_MouseWheelDelta += dy;
    }

    void InputSystem::SetGamepadAxis(uint8_t axis, float value)
    {
        m_GamepadAxisState[axis] = value;
        if (std::abs(value) > 0.2f && m_ActiveDeviceType == InputDeviceType::KeyboardMouse)
        {
            m_ActiveDeviceType = InputDeviceType::GenericGamepad;
            if (m_ActiveGamepad)
            {
                const SDL_GamepadType t = SDL_GetGamepadType(static_cast<SDL_Gamepad *>(m_ActiveGamepad));
                if (t == SDL_GAMEPAD_TYPE_XBOX360 || t == SDL_GAMEPAD_TYPE_XBOXONE)
                    m_ActiveDeviceType = InputDeviceType::Xbox;
                else if (t == SDL_GAMEPAD_TYPE_PS3 || t == SDL_GAMEPAD_TYPE_PS4 || t == SDL_GAMEPAD_TYPE_PS5)
                    m_ActiveDeviceType = InputDeviceType::PlayStation;
            }
        }
    }

    void InputSystem::HandleGamepadEvent(const SDL_Event *event)
    {
        if (!event) return;
        auto detectPadType = [this](SDL_Gamepad *gp)
        {
            if (!gp) { m_ActiveDeviceType = InputDeviceType::GenericGamepad; return; }
            const SDL_GamepadType t = SDL_GetGamepadType(gp);
            if (t == SDL_GAMEPAD_TYPE_XBOX360 || t == SDL_GAMEPAD_TYPE_XBOXONE)
                m_ActiveDeviceType = InputDeviceType::Xbox;
            else if (t == SDL_GAMEPAD_TYPE_PS3 || t == SDL_GAMEPAD_TYPE_PS4 || t == SDL_GAMEPAD_TYPE_PS5)
                m_ActiveDeviceType = InputDeviceType::PlayStation;
            else
                m_ActiveDeviceType = InputDeviceType::GenericGamepad;
        };

        switch (event->type)
        {
        case SDL_EVENT_GAMEPAD_ADDED:
        {
            if (!m_ActiveGamepad)
            {
                if (SDL_Gamepad *gp = SDL_OpenGamepad(event->gdevice.which))
                {
                    m_ActiveGamepad = gp;
                    detectPadType(gp);
                }
            }
            break;
        }
        case SDL_EVENT_GAMEPAD_REMOVED:
        {
            if (m_ActiveGamepad)
            {
                SDL_Gamepad *gp = static_cast<SDL_Gamepad *>(m_ActiveGamepad);
                if (SDL_GetGamepadID(gp) == event->gdevice.which)
                {
                    SDL_CloseGamepad(gp);
                    m_ActiveGamepad = nullptr;
                    m_GamepadAxisState.clear();
                    m_JoystickButtonState.clear();
                    m_ActiveDeviceType = InputDeviceType::KeyboardMouse;
                }
            }
            break;
        }
        case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
            SetJoystickButton(event->gbutton.button, true);
            detectPadType(static_cast<SDL_Gamepad *>(m_ActiveGamepad));
            break;
        case SDL_EVENT_GAMEPAD_BUTTON_UP:
            SetJoystickButton(event->gbutton.button, false);
            break;
        case SDL_EVENT_GAMEPAD_AXIS_MOTION:
        {
            const uint8_t axis = static_cast<uint8_t>(event->gaxis.axis);
            const bool isTrigger = (axis == SDL_GAMEPAD_AXIS_LEFT_TRIGGER || axis == SDL_GAMEPAD_AXIS_RIGHT_TRIGGER);
            const float norm = isTrigger
                ? std::clamp(static_cast<float>(event->gaxis.value) / 32767.0f, 0.0f, 1.0f)
                : std::clamp(static_cast<float>(event->gaxis.value) / 32767.0f, -1.0f, 1.0f);
            SetGamepadAxis(axis, norm);
            break;
        }
        default:
            break;
        }
    }

    void InputSystem::SetKey(SDL_Keycode key, bool pressed)
    {
        const KeyCode kc = static_cast<KeyCode>(key);
        if (pressed)
        {
            s_KeysPressedThisFrame[this].insert(kc);
            if (auto relIt = s_DeferredKeyReleases.find(this); relIt != s_DeferredKeyReleases.end())
                relIt->second.erase(kc);

            bool wasPressed = m_KeyState[kc];
            if (!wasPressed)
            {
                m_KeyState[kc] = true;
                m_KeysDownThisFrame.insert(kc);
                m_ActiveDeviceType = InputDeviceType::KeyboardMouse;
                UpdateActionStateOnKey(kc, true);
            }
        }
        else
        {
            if (auto pressIt = s_KeysPressedThisFrame.find(this);
                pressIt != s_KeysPressedThisFrame.end() && pressIt->second.count(kc) > 0)
            {
                s_DeferredKeyReleases[this].insert(kc);
                return;
            }

            bool wasPressed = m_KeyState[kc];
            if (wasPressed)
            {
                m_KeyState[kc] = false;
                m_KeysUpThisFrame.insert(kc);
                UpdateActionStateOnKey(kc, false);
            }
        }
    }

    void InputSystem::SetModifier(SDL_Keymod mod, bool pressed)
    {
        m_ModifierState[mod] = pressed;
    }

    void InputSystem::SetMouseButton(MouseCode button, bool pressed)
    {
        bool wasPressed = m_MouseButtonState[button];
        if (wasPressed != pressed)
        {
            m_MouseButtonState[button] = pressed;
            if (pressed)
            {
                m_MouseDownThisFrame.insert(button);
                m_ActiveDeviceType = InputDeviceType::KeyboardMouse;
            }
            else
            {
                m_MouseUpThisFrame.insert(button);
            }
            UpdateActionStateOnMouseButton(button, pressed);
        }
    }

    void InputSystem::SetMousePosition(int x, int y)
    {
        m_MousePosition = glm::ivec2(x, y);
        m_MousePositionFloat = glm::vec2(static_cast<float>(x), static_cast<float>(y));
    }

    void InputSystem::SetMousePosition(float x, float y)
    {
        m_MousePositionFloat = glm::vec2(x, y);
        m_MousePosition = glm::ivec2(static_cast<int>(x), static_cast<int>(y));
    }

    void InputSystem::AddMouseDelta(float dx, float dy)
    {
        m_MouseDelta.x += dx;
        m_MouseDelta.y += dy;
    }

    void InputSystem::ResetMouseDelta()
    {
        m_MouseDelta = glm::vec2(0.0f);
        m_MouseWheelDelta = 0.0f;
        m_KeysDownThisFrame.clear();
        m_KeysUpThisFrame.clear();
        m_MouseDownThisFrame.clear();
        m_MouseUpThisFrame.clear();
        s_KeysPressedThisFrame.erase(this);
        if (auto relIt = s_DeferredKeyReleases.find(this); relIt != s_DeferredKeyReleases.end())
        {
            auto deferred = std::move(relIt->second);
            s_DeferredKeyReleases.erase(relIt);
            for (KeyCode kc : deferred)
            {
                if (m_KeyState[kc])
                {
                    m_KeyState[kc] = false;
                    UpdateActionStateOnKey(kc, false);
                }
            }
        }
    }

    void InputSystem::ApplyCursorModeToWindow(CursorMode mode, bool forceApply)
    {
        if (!forceApply && m_CursorMode == mode)
            return;

        m_CursorMode = mode;

        if (!IsWindowVisibleForCursorControl(s_Window))
            return;

        switch (mode)
        {
        case CursorMode::Normal:
        {
            SDL_SetWindowRelativeMouseMode(s_Window->GetWindowHandle(), false);
            SDL_CaptureMouse(false);
            SDL_ShowCursor();
            break;
        }
        case CursorMode::Hidden:
        {
            SDL_SetWindowRelativeMouseMode(s_Window->GetWindowHandle(), false);
            SDL_CaptureMouse(false);
            SDL_HideCursor();
            break;
        }
        case CursorMode::Disabled:
        {
            SDL_SetWindowRelativeMouseMode(s_Window->GetWindowHandle(), true);
            SDL_HideCursor();
            break;
        }
        case CursorMode::Captured:
        {
            SDL_SetWindowRelativeMouseMode(s_Window->GetWindowHandle(), false);
            SDL_CaptureMouse(true);
            SDL_ShowCursor();
            break;
        }
        default:
            break;
        }
    }

    void InputSystem::SetCursorModeImpl(CursorMode mode)
    {
        m_RequestedCursorMode = mode;

        if (m_CursorForceUnlocked && mode != CursorMode::Normal)
        {
            ApplyCursorModeToWindow(CursorMode::Normal);
            return;
        }

        ApplyCursorModeToWindow(mode);
    }

    void InputSystem::SetCursorForceUnlockedImpl(bool forceUnlocked)
    {
        if (m_CursorForceUnlocked == forceUnlocked)
            return;

        m_CursorForceUnlocked = forceUnlocked;
        if (m_CursorForceUnlocked)
        {
            ApplyCursorModeToWindow(CursorMode::Normal, true);
        }
        else
        {
            ApplyCursorModeToWindow(m_RequestedCursorMode, true);
            if (m_RequestedCursorMode == CursorMode::Disabled)
            {
                SetMouseToCenter();
            }
        }
    }

    void InputSystem::ResetCursorStateImpl()
    {
        s_KeysPressedThisFrame.erase(this);
        s_DeferredKeyReleases.erase(this);
        m_RequestedCursorMode = CursorMode::Normal;
        m_CursorForceUnlocked = false;
        ApplyCursorModeToWindow(CursorMode::Normal, true);
    }

    void EditorInputSystem::ProcessEvent(SDL_Event* event)
    {
        switch (event->type)
        {
        case SDL_EVENT_KEY_DOWN:
            SetModifier(KeyMod::Shift, event->key.mod & SDL_KMOD_SHIFT);
            SetModifier(KeyMod::Control, event->key.mod & SDL_KMOD_CTRL);
            SetModifier(KeyMod::LeftAlt, event->key.mod & SDL_KMOD_LALT);
            SetModifier(KeyMod::RightAlt, event->key.mod & SDL_KMOD_RALT);
            SetModifier(KeyMod::LeftShift, event->key.mod & SDL_KMOD_LSHIFT);
            SetModifier(KeyMod::RightShift, event->key.mod & SDL_KMOD_RSHIFT);
            SetModifier(KeyMod::LeftControl, event->key.mod & SDL_KMOD_LCTRL);
            SetModifier(KeyMod::RightControl, event->key.mod & SDL_KMOD_RCTRL);
            // Reserve Shift+F1 for editor cursor force-unlock so game input never receives it.
            if (!(event->key.key == SDLK_F1 && (event->key.mod & SDL_KMOD_SHIFT)))
            {
                SetKey(event->key.key, true);
            }
            break;
        case SDL_EVENT_KEY_UP:
            SetModifier(KeyMod::Shift, event->key.mod & SDL_KMOD_SHIFT);
            SetModifier(KeyMod::Control, event->key.mod & SDL_KMOD_CTRL);
            SetModifier(KeyMod::LeftAlt, event->key.mod & SDL_KMOD_LALT);
            SetModifier(KeyMod::RightAlt, event->key.mod & SDL_KMOD_RALT);
            SetModifier(KeyMod::LeftShift, event->key.mod & SDL_KMOD_LSHIFT);
            SetModifier(KeyMod::RightShift, event->key.mod & SDL_KMOD_RSHIFT);
            SetModifier(KeyMod::LeftControl, event->key.mod & SDL_KMOD_LCTRL);
            SetModifier(KeyMod::RightControl, event->key.mod & SDL_KMOD_RCTRL);
            SetKey(event->key.key, false);
            break;
        case SDL_EVENT_MOUSE_BUTTON_DOWN:
            SetMousePosition((int)event->button.x, (int)event->button.y);
            SetMouseButton(event->button.button, true);
            break;
        case SDL_EVENT_MOUSE_BUTTON_UP:
            SetMouseButton(event->button.button, false);
            break;
        case SDL_EVENT_MOUSE_MOTION:
            SetMousePosition((int)event->motion.x, (int)event->motion.y);
            AddMouseDelta(event->motion.xrel, event->motion.yrel);
            break;
        case SDL_EVENT_MOUSE_WHEEL:
            AddMouseWheelDelta(event->wheel.y);
            break;
        case SDL_EVENT_WINDOW_FOCUS_LOST:
            SetMouseButton(Mouse::ButtonLeft, false);
            SetMouseButton(Mouse::ButtonMiddle, false);
            SetMouseButton(Mouse::ButtonRight, false);
            break;
        case SDL_EVENT_GAMEPAD_ADDED:
        case SDL_EVENT_GAMEPAD_REMOVED:
        case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
        case SDL_EVENT_GAMEPAD_BUTTON_UP:
        case SDL_EVENT_GAMEPAD_AXIS_MOTION:
            HandleGamepadEvent(event);
            break;
        }
    }

    void GameInputSystem::ProcessEvent(SDL_Event* event)
    {
        switch (event->type)
        {
        case SDL_EVENT_KEY_DOWN:
            SetModifier(KeyMod::Shift, event->key.mod & SDL_KMOD_SHIFT);
            SetModifier(KeyMod::Control, event->key.mod & SDL_KMOD_CTRL);
            SetModifier(KeyMod::LeftAlt, event->key.mod & SDL_KMOD_LALT);
            SetModifier(KeyMod::RightAlt, event->key.mod & SDL_KMOD_RALT);
            SetModifier(KeyMod::LeftShift, event->key.mod & SDL_KMOD_LSHIFT);
            SetModifier(KeyMod::RightShift, event->key.mod & SDL_KMOD_RSHIFT);
            SetModifier(KeyMod::LeftControl, event->key.mod & SDL_KMOD_LCTRL);
            SetModifier(KeyMod::RightControl, event->key.mod & SDL_KMOD_RCTRL);
            // Reserve Shift+F1 for editor cursor force-unlock so game input never receives it.
            if (!(event->key.key == SDLK_F1 && (event->key.mod & SDL_KMOD_SHIFT)))
            {
                SetKey(event->key.key, true);
            }
            break;
        case SDL_EVENT_KEY_UP:
            SetModifier(KeyMod::Shift, event->key.mod & SDL_KMOD_SHIFT);
            SetModifier(KeyMod::Control, event->key.mod & SDL_KMOD_CTRL);
            SetModifier(KeyMod::LeftAlt, event->key.mod & SDL_KMOD_LALT);
            SetModifier(KeyMod::RightAlt, event->key.mod & SDL_KMOD_RALT);
            SetModifier(KeyMod::LeftShift, event->key.mod & SDL_KMOD_LSHIFT);
            SetModifier(KeyMod::RightShift, event->key.mod & SDL_KMOD_RSHIFT);
            SetModifier(KeyMod::LeftControl, event->key.mod & SDL_KMOD_LCTRL);
            SetModifier(KeyMod::RightControl, event->key.mod & SDL_KMOD_RCTRL);
            SetKey(event->key.key, false);
            break;
        case SDL_EVENT_MOUSE_BUTTON_DOWN:
            SetMousePosition((int)event->button.x, (int)event->button.y);
            SetMouseButton(event->button.button, true);
            break;
        case SDL_EVENT_MOUSE_BUTTON_UP:
            SetMouseButton(event->button.button, false);
            break;
        case SDL_EVENT_MOUSE_MOTION:
            SetMousePosition((int)event->motion.x, (int)event->motion.y);
            AddMouseDelta(event->motion.xrel, event->motion.yrel);
            break;
        case SDL_EVENT_MOUSE_WHEEL:
            AddMouseWheelDelta(event->wheel.y);
            break;
        case SDL_EVENT_WINDOW_FOCUS_LOST:
            SetMouseButton(Mouse::ButtonLeft, false);
            SetMouseButton(Mouse::ButtonMiddle, false);
            SetMouseButton(Mouse::ButtonRight, false);
            break;
        case SDL_EVENT_GAMEPAD_ADDED:
        case SDL_EVENT_GAMEPAD_REMOVED:
        case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
        case SDL_EVENT_GAMEPAD_BUTTON_UP:
        case SDL_EVENT_GAMEPAD_AXIS_MOTION:
            HandleGamepadEvent(event);
            break;
        }

        if (event->type == SDL_EVENT_MOUSE_MOTION)
        {
            float mouseX = event->motion.x;
            float mouseY = event->motion.y;

            if (m_GameplayMousePositionEnabled)
            {
                mouseX = m_GameplayMousePosition.x;
                mouseY = m_GameplayMousePosition.y;
            }

            if (GameUISystem::IsMouseOverUI(mouseX, mouseY))
            {
                GameUISystem::HandleMouseMotion(mouseX, mouseY);
                SceneInput::CancelWorldHover();
            }
            else
            {
                SceneInput::HandleMouseMotion(mouseX, mouseY);
            }
        }
    }

    void SceneInput::SetSceneContext(Scene* scene)
    {
    }

    void SceneInput::HandleMouseMotion(float mouseX, float mouseY)
    {
    }

    void SceneInput::CancelWorldHover()
    {
    }
}
