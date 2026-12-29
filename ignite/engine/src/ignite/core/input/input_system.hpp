// Copyright (c) 2026 Evangelion Manuhutu

#pragma once
#ifndef IGN_INPUT_SYSTEM_HPP
#define IGN_INPUT_SYSTEM_HPP

#include "ignite/core/types.hpp"

#include <glm/vec2.hpp>
#include <unordered_map>
#include "input_layer.hpp"
#include "key_codes.hpp"
#include "mouse_codes.hpp"
#include "enhanced_input.hpp"
#include "ignite/core/subsystem.hpp"
#include "SDL3/SDL_events.h"
#include <unordered_set>

namespace ignite
{
	class Scene;
	class Window;

	enum class CursorMode
	{
		Normal,
		Hidden,
		Disabled,
		Captured
	};

	class IGN_API InputSystem : public Subsystem
	{
	public:
		virtual void Init() override;
		virtual void Shutdown() override;

		virtual void ProcessEvent(SDL_Event *event) = 0;

		static bool IsKeyPressed(KeyCode keycode);
		static bool IsModifierPressed(KeyModCode modcode);
		static bool IsMouseButtonPressed(MouseCode button);
		static bool WasKeyPressedThisFrame(KeyCode keycode);
		static bool WasKeyReleasedThisFrame(KeyCode keycode);
		static bool WasMouseButtonPressedThisFrame(MouseCode button);
		static bool WasMouseButtonReleasedThisFrame(MouseCode button);
		static float GetMouseWheelDelta();
		static bool IsGamepadButtonPressed(uint8_t button);
		static float GetGamepadAxis(uint8_t axis);
		static InputDeviceType GetActiveDeviceType();
		static bool SetGamepadRumble(float lowFreq, float highFreq, uint32_t durationMs);
		static EnhancedInputSubsystem &GetEnhancedInput();
		static glm::ivec2 GetMousePosition();
		static glm::vec2 GetMousePositionFloat();
		static glm::vec2 GetMouseDelta();

		static bool IsActionPressed(const std::string &actionName);
		static void SetInputMapping(Ref<class InputMapping> mapping);

		static glm::vec2 GetGameplayMousePosition();
		static void SetGameplayMousePosition(float x, float y, bool enabled);
		static bool IsGameplayMousePositionEnabled();
		static void SetSyntheticMouseOverride(bool enabled, float x = 0.0f, float y = 0.0f);
		static bool IsSyntheticMouseOverrideActive();

		static void SetActiveSystem(InputSystem* system);
		static InputSystem* GetActiveSystem() { return s_ActiveSystem; }

		static void SetWindow(Window* win);
		static Window* GetWindow();
		static bool IsRelativeDragActive();

		static void SetMouseToCenter();
		static void SetCursorMode(CursorMode mode);
		static CursorMode GetCursorMode();
		static CursorMode GetRequestedCursorMode();
		static void SetCursorForceUnlocked(bool forceUnlocked);
		static bool IsCursorForceUnlocked();
		static void ResetCursorState();

		static void SetGameplayInputEnabled(bool enabled);
		static bool IsGameplayInputEnabled();

		// Instance implementations
		bool IsKeyPressedImpl(KeyCode keycode) const;
		bool IsModifierPressedImpl(KeyModCode modcode) const;
		bool IsMouseButtonPressedImpl(MouseCode button) const;
		bool WasKeyPressedThisFrameImpl(KeyCode keycode) const;
		bool WasKeyReleasedThisFrameImpl(KeyCode keycode) const;
		bool WasMouseButtonPressedThisFrameImpl(MouseCode button) const;
		bool WasMouseButtonReleasedThisFrameImpl(MouseCode button) const;
		glm::vec2 GetMouseDeltaImpl() const { return m_MouseDelta; }
		float GetMouseWheelDeltaImpl() const { return m_MouseWheelDelta; }
		bool IsGamepadButtonPressedImpl(uint8_t button) const;
		float GetGamepadAxisImpl(uint8_t axis) const;
		InputDeviceType GetActiveDeviceTypeImpl() const { return m_ActiveDeviceType; }
		bool SetGamepadRumbleImpl(float lowFreq, float highFreq, uint32_t durationMs);
		EnhancedInputSubsystem &GetEnhancedInputImpl() { return m_EnhancedInput; }
		const EnhancedInputSubsystem &GetEnhancedInputImpl() const { return m_EnhancedInput; }
		glm::ivec2 GetMousePositionImpl() const { return m_MousePosition; }
		glm::vec2 GetMousePositionFloatImpl() const { return m_MousePositionFloat; }

		bool IsActionPressedImpl(const std::string &actionName) const;
		void SetInputMappingImpl(Ref<class InputMapping> mapping);

		void SetKey(SDL_Keycode key, bool pressed);
		void SetModifier(SDL_Keymod mod, bool pressed);
		void SetMouseButton(MouseCode button, bool pressed);
		void SetJoystickButton(uint8_t button, bool pressed);
		void SetMousePosition(int x, int y);
		void SetMousePosition(float x, float y);
		void AddMouseDelta(float dx, float dy);
		void AddMouseWheelDelta(float dy);
		void SetGamepadAxis(uint8_t axis, float value);
		void HandleGamepadEvent(const SDL_Event *event);
		void ResetMouseDelta();
		void SetRelativeDragActive(bool active) { m_RelativeDragActive = active; }
		void SetCursorModeImpl(CursorMode mode);
		void SetCursorForceUnlockedImpl(bool forceUnlocked);
		void ResetCursorStateImpl();
		void ApplyCursorModeToWindow(CursorMode mode, bool forceApply = false);

	protected:
		void UpdateActionStateOnKey(KeyCode key, bool pressed);
		void UpdateActionStateOnMouseButton(MouseCode button, bool pressed);
		void UpdateActionStateOnJoystickButton(uint8_t button, bool pressed);

		std::unordered_map<KeyCode, bool> m_KeyState;
		std::unordered_map<KeyModCode, bool> m_ModifierState;
		std::unordered_map<MouseCode, bool> m_MouseButtonState;
		std::unordered_map<uint8_t, bool> m_JoystickButtonState;
		std::unordered_map<uint8_t, float> m_GamepadAxisState;
		std::unordered_set<KeyCode> m_KeysDownThisFrame;
		std::unordered_set<KeyCode> m_KeysUpThisFrame;
		std::unordered_set<MouseCode> m_MouseDownThisFrame;
		std::unordered_set<MouseCode> m_MouseUpThisFrame;
		glm::ivec2 m_MousePosition{ 0 };
		glm::vec2 m_MousePositionFloat{ 0.0f };
		glm::vec2 m_MouseDelta{ 0.0f };
		float m_MouseWheelDelta = 0.0f;
		InputDeviceType m_ActiveDeviceType = InputDeviceType::KeyboardMouse;
		EnhancedInputSubsystem m_EnhancedInput;
		void *m_ActiveGamepad = nullptr; // SDL_Gamepad*
		bool m_RelativeDragActive = false;
		CursorMode m_CursorMode = CursorMode::Normal;
		CursorMode m_RequestedCursorMode = CursorMode::Normal;
		bool m_CursorForceUnlocked = false;

		Ref<class InputMapping> m_InputMapping;
		std::unordered_map<std::string, int> m_ActionPressCounts;

	private:
		static InputSystem* s_ActiveSystem;
		static Window* s_Window;
	};

	class IGN_API EditorInputSystem : public InputSystem
	{
	public:
		virtual void ProcessEvent(SDL_Event* event) override;
	};

	class IGN_API GameInputSystem : public InputSystem
	{
	public:
		virtual void ProcessEvent(SDL_Event* event) override;

		void SetGameplayMousePosition(float x, float y, bool enabled)
		{
			m_GameplayMousePosition = glm::vec2(x, y);
			m_GameplayMousePositionEnabled = enabled;
		}

		glm::vec2 GetGameplayMousePosition() const { return m_GameplayMousePosition; }
		bool IsGameplayMousePositionEnabled() const { return m_GameplayMousePositionEnabled; }

	private:
		glm::vec2 m_GameplayMousePosition{ 0.0f };
		bool m_GameplayMousePositionEnabled = false;
	};

	class IGN_API SceneInput : public Subsystem
	{
	public:
		static void SetSceneContext(Scene* scene);
		static void HandleMouseMotion(float mouseX, float mouseY);
		static void CancelWorldHover();
	};
}

#endif

