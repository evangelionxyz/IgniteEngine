//Copyright (c) 2026 Evangelion Manuhutu | IGNITE STUDIO

#include "ignite_pch.hpp"
#include "editor_camera.hpp"

#include "ignite/core/application.hpp"
#include "ignite/core/input/input_system.hpp"

#include <cmath>

namespace ignite
{
    namespace
    {
        // Converts a per-60Hz-frame damping factor d in (0, 1) into an exact exponential
        // decay over deltaTime, plus the analytical integral int_0^dt exp(-k*t) dt so velocity
        // integration and decay match identically regardless of framerate.
        void ComputeExponentialDecay(float dampingPer60HzFrame, float deltaTime, float &outDecay, float &outIntegratedDt)
        {
            const float dt = glm::clamp(deltaTime, 0.0001f, 0.5f);
            if (dampingPer60HzFrame <= 0.0001f)
            {
                outDecay = 0.0f;
                outIntegratedDt = 0.0f;
                return;
            }
            const float d = glm::clamp(dampingPer60HzFrame, 0.0001f, 0.9999f);
            const float k = -60.0f * std::log(d);
            outDecay = std::exp(-k * dt);
            outIntegratedDt = (k > 1e-4f) ? ((1.0f - outDecay) / k) : dt;
        }
    }

    EditorCamera::EditorCamera(const std::string &name)
        : m_Name(name)
    {
    }

    void EditorCamera::SetView(const glm::mat4 &view)
    {
        m_View = view;
    }

    void EditorCamera::SetOrientationFromView(const glm::mat4 &view)
    {
        const glm::vec3 forward(view[0][2], view[1][2], view[2][2]);
        const glm::vec3 right(view[0][0], view[1][0], view[2][0]);
        const bool isTopBottom = std::abs(forward.y) > 0.999f;

        if (isTopBottom)
        {
            pitch = (forward.y < 0.0f) ? glm::half_pi<float>() : -glm::half_pi<float>();
            yaw = std::atan2(right.x, -right.z);
            if (projectionType == ProjectionType::Orthographic && m_NavigationMode != NavigationMode::Mode2D)
            {
                m_ViewPreset = (forward.y < 0.0f) ? EditorViewPreset::Top : EditorViewPreset::Bottom;
            }
            else
            {
                pitch = glm::clamp(pitch, controls.minPitch, controls.maxPitch);
            }
        }
        else
        {
            const float maxPitchLimit = (projectionType == ProjectionType::Orthographic) ? glm::half_pi<float>() : controls.maxPitch;
            const float minPitchLimit = (projectionType == ProjectionType::Orthographic) ? -glm::half_pi<float>() : controls.minPitch;
            pitch = glm::clamp(std::asin(glm::clamp(-forward.y, -1.0f, 1.0f)), minPitchLimit, maxPitchLimit);
            yaw = std::atan2(-forward.z, -forward.x);
            if (projectionType == ProjectionType::Orthographic && m_NavigationMode != NavigationMode::Mode2D)
            {
                m_ViewPreset = EditorViewPreset::Orthographic2_5D;
            }
        }

        UpdateSphericalPosition();
        UpdateView();
    }

    bool EditorCamera::IsCardinalView() const
    {
        return m_ViewPreset == EditorViewPreset::Top
            || m_ViewPreset == EditorViewPreset::Bottom
            || m_ViewPreset == EditorViewPreset::Front
            || m_ViewPreset == EditorViewPreset::Back
            || m_ViewPreset == EditorViewPreset::Left
            || m_ViewPreset == EditorViewPreset::Right;
    }

    void EditorCamera::SetViewPreset(EditorViewPreset preset)
    {
        const bool wasPerspective = (projectionType == ProjectionType::Perspective);
        const bool wasOrtho = (projectionType == ProjectionType::Orthographic);

        m_FocusActive = false;
        m_AngularVelocity = glm::vec2(0.0f);
        m_PanVelocity = glm::vec2(0.0f);
        m_ZoomVelocity = 0.0f;

        if (preset == EditorViewPreset::Mode2D)
        {
            SetNavigationMode(NavigationMode::Mode2D);
            return;
        }

        const EditorViewPreset previousPreset = m_ViewPreset;
        if (previousPreset == EditorViewPreset::Perspective && preset != EditorViewPreset::Perspective)
        {
            if (m_NavigationMode == NavigationMode::Fly || m_NavigationMode == NavigationMode::Orbit)
            {
                m_LastPerspectiveNavigationMode = m_NavigationMode;
            }
        }
        m_ViewPreset = preset;

        if (preset == EditorViewPreset::Perspective)
        {
            m_NavigationMode = m_LastPerspectiveNavigationMode;
            projectionType = ProjectionType::Perspective;
            if (wasOrtho)
            {
                const float tanHalfFov = std::max(std::tan(glm::radians(fov) * 0.5f), 1e-4f);
                m_Distance = glm::clamp(orthoSize / (2.0f * tanHalfFov), controls.minDistance, controls.maxDistance);
            }
            pitch = glm::clamp(pitch, controls.minPitch, controls.maxPitch);
        }
        else
        {
            if (m_NavigationMode == NavigationMode::Mode2D || m_NavigationMode == NavigationMode::Fly)
            {
                m_NavigationMode = NavigationMode::Orbit;
            }
            projectionType = ProjectionType::Orthographic;
            if (wasPerspective)
            {
                const float tanHalfFov = std::max(std::tan(glm::radians(fov) * 0.5f), 1e-4f);
                orthoSize = glm::clamp(2.0f * m_Distance * tanHalfFov, 0.1f, controls.maxOrthoSize);
            }

            constexpr float kHalfPi = glm::half_pi<float>();
            constexpr float kPi = glm::pi<float>();
            switch (preset)
            {
                case EditorViewPreset::Front:
                    yaw = kHalfPi;
                    pitch = 0.0f;
                    break;
                case EditorViewPreset::Back:
                    yaw = -kHalfPi;
                    pitch = 0.0f;
                    break;
                case EditorViewPreset::Right:
                    yaw = 0.0f;
                    pitch = 0.0f;
                    break;
                case EditorViewPreset::Left:
                    yaw = kPi;
                    pitch = 0.0f;
                    break;
                case EditorViewPreset::Top:
                    yaw = kHalfPi;
                    pitch = kHalfPi;
                    break;
                case EditorViewPreset::Bottom:
                    yaw = kHalfPi;
                    pitch = -kHalfPi;
                    break;
                case EditorViewPreset::Orthographic2_5D:
                    if (previousPreset == EditorViewPreset::Mode2D || previousPreset == EditorViewPreset::Top
                        || previousPreset == EditorViewPreset::Bottom || previousPreset == EditorViewPreset::Front
                        || previousPreset == EditorViewPreset::Back || previousPreset == EditorViewPreset::Left
                        || previousPreset == EditorViewPreset::Right)
                    {
                        yaw = glm::radians(45.0f);
                        pitch = glm::radians(35.2643897f);
                    }
                    else
                    {
                        pitch = glm::clamp(pitch, controls.minPitch, controls.maxPitch);
                    }
                    break;
                default:
                    break;
            }
        }

        UpdateSphericalPosition();
        UpdateView();
        if (m_ViewportSize.x > 0 && m_ViewportSize.y > 0)
        {
            UpdateProjection(m_ViewportSize.x, m_ViewportSize.y);
        }
    }

    void EditorCamera::FocusTarget(const glm::vec3 &target, float distance)
    {
        m_FocusTarget = target;
        m_FocusDistance = glm::clamp(distance, controls.minDistance, controls.maxDistance);
        m_FocusActive = true;
    }

    void EditorCamera::SetNavigationMode(NavigationMode mode)
    {
        if (m_NavigationMode == mode)
            return;

        const NavigationMode previousMode = m_NavigationMode;
        glm::vec3 previousForward = m_Target - position;
        if (glm::length(previousForward) < 0.0001f)
        {
            previousForward = { 0.0f, 0.0f, -1.0f };
        }
        else
        {
            previousForward = glm::normalize(previousForward);
        }

        m_NavigationMode = mode;
        if (mode == NavigationMode::Fly || mode == NavigationMode::Orbit)
        {
            m_LastPerspectiveNavigationMode = mode;
        }

        if (m_NavigationMode == NavigationMode::Mode2D)
        {
            m_ViewPreset = EditorViewPreset::Mode2D;
            projectionType = ProjectionType::Orthographic;
            m_Target.z = 0.0f;
            m_Distance = glm::clamp(m_Distance, controls.minDistance, controls.maxDistance);
            position = { m_Target.x, m_Target.y, m_Distance };
            pitch = 0.0f;
            yaw = 0.0f;
        }
        else
        {
            if (projectionType == ProjectionType::Orthographic)
            {
                projectionType = ProjectionType::Perspective;
            }
            m_ViewPreset = EditorViewPreset::Perspective;

            if (previousMode == NavigationMode::Fly && m_NavigationMode == NavigationMode::Orbit)
            {
                m_Distance = glm::clamp(m_Distance, controls.minDistance, controls.maxDistance);
                const glm::vec3 forward = GetForwardDirection();
                m_Target = position + forward * m_Distance;
            }
            else if (previousMode == NavigationMode::Orbit && m_NavigationMode == NavigationMode::Fly)
            {
                const glm::vec3 forward = glm::normalize(previousForward);
                pitch = glm::clamp(std::asin(glm::clamp(-forward.y, -1.0f, 1.0f)), controls.minPitch, controls.maxPitch);
                yaw = std::atan2(-forward.z, -forward.x);
                m_Distance = glm::clamp(glm::distance(position, m_Target), controls.minDistance, controls.maxDistance);
                m_Target = position + GetForwardDirection() * m_Distance;
            }
            else
            {
                m_Distance = glm::clamp(glm::distance(position, m_Target), controls.minDistance, controls.maxDistance);
            }
        }

        UpdateView();
        if (m_ViewportSize.x > 0 && m_ViewportSize.y > 0)
        {
            UpdateProjection(m_ViewportSize.x, m_ViewportSize.y);
        }
    }

    void EditorCamera::ResetControlSettings()
    {
        controls = Controls{};
        m_FlySpeed = 6.0f;
        m_FocusSpeed = 8.0f;
        fov = 45.0f;
        nearPlane = 0.1f;
        farPlane = 500.0f;
    }

    void EditorCamera::ResetMouseTracking()
    {
        const glm::vec2 pos = InputSystem::GetMousePositionFloat();
        mouse.position = pos;
        mouse.lastPosition = pos;
        mouse.delta = glm::vec2(0.0f);
        m_AngularVelocity = glm::vec2(0.0f);
    }

    void EditorCamera::UpdateMouseState()
    {
        // Store last position before updating
        mouse.lastPosition = mouse.position;

        // Read sub-pixel float position so normal cursor drags avoid int truncation jitter
        mouse.position = InputSystem::GetMousePositionFloat();

        // During an explicit relative drag (GPUI frame-polled camera drag or SDL
        // relative mouse mode), ALWAYS consume raw relative delta — never fall back
        // to position subtraction even when delta is (0, 0), or idle frames jump.
        if (InputSystem::IsRelativeDragActive() || InputSystem::GetCursorMode() == CursorMode::Disabled)
        {
            mouse.delta = InputSystem::GetMouseDelta();
        }
        else
        {
            mouse.delta = mouse.position - mouse.lastPosition;
        }

        // update button states
        mouse.leftButtonDown = InputSystem::IsMouseButtonPressed(Mouse::ButtonLeft);
        mouse.middleButtonDown = InputSystem::IsMouseButtonPressed(Mouse::ButtonMiddle);
        mouse.rightButtonDown = InputSystem::IsMouseButtonPressed(Mouse::ButtonRight);
    }

    void EditorCamera::UpdateSphericalPosition()
    {
        if (projectionType == ProjectionType::Orthographic && m_NavigationMode != NavigationMode::Mode2D)
        {
            const float cp = std::cos(pitch);
            const float sp = std::sin(pitch);
            const float cy = std::cos(yaw);
            const float sy = std::sin(yaw);
            const glm::vec3 forward(-cp * cy, -sp, -cp * sy);
            const float safeMaxDist = glm::max(farPlane * 0.45f, 50.0f);
            const float effDist = glm::min(glm::max(m_Distance, glm::max(orthoSize * 2.5f, 50.0f)), safeMaxDist);
            position = m_Target - forward * effDist;
            return;
        }

        position.x = m_Target.x + m_Distance * std::cos(pitch) * std::cos(yaw);
        position.y = m_Target.y + m_Distance * std::sin(pitch);
        position.z = m_Target.z + m_Distance * std::cos(pitch) * std::sin(yaw);
    }

    void EditorCamera::HandleOrbit(float deltaTime)
    {
        (void)deltaTime;
        if (m_NavigationMode != NavigationMode::Orbit)
        {
            return;
        }

        if (mouse.rightButtonDown)
        {
            glm::vec2 delta = mouse.delta;

            // handle zoom
            if (InputSystem::IsModifierPressed(KeyMod::LeftControl))
            {
                delta.y *= -0.5f; // inverting mouse y

                if (delta.y != 0.0f)
                {
                    // apply zoom velocity for smooth zooming (scaled to match ApplyInertia's 10x distance rate)
                    if (controls.enableInertia)
                    {
                        m_ZoomVelocity += delta.y * 0.1f;
                    }
                    else
                    {
                        // direct zoom for immediate response
                        m_Distance -= delta.y;
                        m_Distance = glm::clamp(m_Distance, controls.minDistance, controls.maxDistance);
                    }
                }
            }
            else // handle orbit
            {
                if (projectionType == ProjectionType::Orthographic && IsCardinalView())
                {
                    m_ViewPreset = EditorViewPreset::Orthographic2_5D;
                }

                // Apply direct 1:1 rotation while dragging so mouse feel stays crisp and stutter-free.
                // Only record smoothed angular velocity without double-integrating the same frame.
                yaw += delta.x * controls.mouseSensitivity;
                pitch += delta.y * controls.mouseSensitivity;
                pitch = glm::clamp(pitch, controls.minPitch, controls.maxPitch);

                if (controls.enableInertia && projectionType == ProjectionType::Perspective)
                {
                    m_AngularVelocity = glm::vec2(0.0f);
                }
            }
        }
    }

    void EditorCamera::HandleFly(float deltaTime)
    {
        if (m_NavigationMode != NavigationMode::Fly)
            return;

        // Alt + drag is handled by HandleFlyAltOrbit (orbit around the selection).
        const bool altDown = InputSystem::IsModifierPressed(KeyMod::LeftAlt)
            || InputSystem::IsModifierPressed(KeyMod::RightAlt);
        if (altDown && (mouse.leftButtonDown || mouse.rightButtonDown))
            return;

        glm::vec3 moveDir(0.0f);
        if (mouse.rightButtonDown)
        {
            m_FocusActive = false;

            const glm::vec2 delta = mouse.delta;
            yaw += delta.x * controls.mouseSensitivity;
            pitch += delta.y * controls.mouseSensitivity;
            pitch = glm::clamp(pitch, controls.minPitch, controls.maxPitch);

            if (InputSystem::IsKeyPressed(Key::W))
            {
                moveDir += GetForwardDirection();
            }
            if (InputSystem::IsKeyPressed(Key::S))
            {
                moveDir -= GetForwardDirection();
            }
            if (InputSystem::IsKeyPressed(Key::D))
            {
                moveDir += GetRightDirection();
            }
            if (InputSystem::IsKeyPressed(Key::A))
            {
                moveDir -= GetRightDirection();
            }
        }

        if (glm::length(moveDir) > 0.0f)
        {
            float speed = m_FlySpeed;
            if (InputSystem::IsModifierPressed(KeyMod::LeftShift) || InputSystem::IsModifierPressed(KeyMod::RightShift))
                speed *= 2.5f;

            if (InputSystem::IsModifierPressed(KeyMod::LeftControl) || InputSystem::IsModifierPressed(KeyMod::RightControl))
                speed *= 0.35f;

            position += glm::normalize(moveDir) * speed * deltaTime;
        }

        m_Target = position + GetForwardDirection() * glm::max(m_Distance, 1.0f);
    }

    void EditorCamera::HandleFlyAltOrbit(float deltaTime, const glm::vec3 &orbitPivot, bool hasOrbitPivot)
    {
        (void)deltaTime;
        const bool altDown = InputSystem::IsModifierPressed(KeyMod::LeftAlt)
            || InputSystem::IsModifierPressed(KeyMod::RightAlt);
        const bool dragActive = (m_NavigationMode == NavigationMode::Fly)
            && altDown
            && (mouse.leftButtonDown || mouse.rightButtonDown);

        if (!dragActive)
        {
            m_AltOrbitActive = false;
            return;
        }

        if (!m_AltOrbitActive)
        {
            m_FocusActive = false;
            m_Target = hasOrbitPivot
                ? orbitPivot
                : (position + GetForwardDirection() * glm::max(m_Distance, 1.0f));

            const glm::vec3 offset = position - m_Target;
            const float len = glm::length(offset);
            m_Distance = glm::clamp(len > 1e-4f ? len : m_Distance, controls.minDistance, controls.maxDistance);
            if (len > 1e-4f)
            {
                const glm::vec3 dir = offset / len;
                pitch = glm::clamp(std::asin(glm::clamp(dir.y, -1.0f, 1.0f)), controls.minPitch, controls.maxPitch);
                yaw = std::atan2(dir.z, dir.x);
            }
            m_AltOrbitActive = true;
        }

        yaw += mouse.delta.x * controls.mouseSensitivity;
        pitch = glm::clamp(pitch + mouse.delta.y * controls.mouseSensitivity, controls.minPitch, controls.maxPitch);
        UpdateSphericalPosition();
    }

    void EditorCamera::HandlePan(float deltaTime)
    {
        (void)deltaTime;

        if (!mouse.middleButtonDown && !(m_NavigationMode == NavigationMode::Mode2D && mouse.rightButtonDown))
        {
            return;
        }

        const glm::vec2 delta = mouse.delta;
        if (delta.x == 0.0f && delta.y == 0.0f)
        {
            return;
        }

        const uint32_t safeHeight = glm::max(m_ViewportSize.y, 1u);
        float panUnitsPerPixel = controls.panSensitivity;

        if (projectionType == ProjectionType::Orthographic)
        {
            const float minOrthoSize = 0.1f;
            orthoSize = glm::max(orthoSize, minOrthoSize);
            panUnitsPerPixel = orthoSize / safeHeight;
        }
        else
        {
            const float distanceScale = glm::max(m_Distance, controls.minDistance);
            const float worldHeight = 2.0f * std::tan(glm::radians(fov) * 0.5f) * distanceScale;
            panUnitsPerPixel = worldHeight / safeHeight;
        }

        if (m_NavigationMode == NavigationMode::Mode2D)
        {
            m_Target.x += -delta.x * panUnitsPerPixel;
            m_Target.y += delta.y * panUnitsPerPixel;

            if (m_PanSnapValue > 0.0f)
            {
                m_Target.x = std::round(m_Target.x / m_PanSnapValue) * m_PanSnapValue;
                m_Target.y = std::round(m_Target.y / m_PanSnapValue) * m_PanSnapValue;
            }

            return;
        }

        const glm::vec3 rightVector = GetRightDirection();
        const glm::vec3 upVector = GetUpDirection();
        const glm::vec3 panVector = rightVector * (-delta.x * panUnitsPerPixel) + upVector * (delta.y * panUnitsPerPixel);

        if (m_NavigationMode == NavigationMode::Fly)
        {
            position += panVector;
            m_Target += panVector;
            return;
        }

        if (m_NavigationMode == NavigationMode::Orbit)
        {
            m_Target += panVector;
            if (controls.enableInertia && projectionType == ProjectionType::Perspective)
            {
                m_PanVelocity = delta * panUnitsPerPixel;
            }
        }
    }

    void EditorCamera::HandleZoom(float deltaTime)
    {
        (void)deltaTime;
        float wheelDelta = 0.0f;

        // check for scroll wheel input
        if (mouse.scroll.y != 0)
        {
            m_FocusActive = false;

            wheelDelta = static_cast<float>(mouse.scroll.y);

            // reset scroll after processing
            mouse.scroll.y = 0;
        }

        if (wheelDelta != 0.0f)
        {
            if (m_NavigationMode == NavigationMode::Fly)
            {
                // Right mouse down == Adjusting fly speed
                if (mouse.rightButtonDown)
                {
                    SetFlySpeed(m_FlySpeed + wheelDelta * 0.5f);
                }
                else
                {
                    position += GetForwardDirection() * (wheelDelta * controls.zoomSensitivity);
                    m_Target = position + GetForwardDirection() * glm::max(m_Distance, 1.0f);
                }
            }
            else if (projectionType == ProjectionType::Orthographic)
            {
                const float minOrthoSize = 0.1f;
                const float zoomStep = glm::max(orthoSize * 0.12f, 0.01f);
                orthoSize -= wheelDelta * controls.zoomSensitivity * zoomStep;
                orthoSize = glm::clamp(orthoSize, minOrthoSize, controls.maxOrthoSize);
                m_Distance = glm::clamp(orthoSize, controls.minDistance, controls.maxDistance);
                m_ZoomVelocity = 0.0f;

                if (m_ViewportSize.x > 0.0f && m_ViewportSize.y > 0.0f)
                {
                    UpdateView();
                    UpdateProjection(m_ViewportSize.x, m_ViewportSize.y);
                }
            }
            else
            {
                // Apply zoom velocity for smooth zooming (integrated & damped in ApplyInertia)
                if (controls.enableInertia)
                {
                    m_ZoomVelocity += wheelDelta * controls.zoomSensitivity;
                }
                else
                {
                    // Direct zoom for immediate response
                    m_Distance -= wheelDelta * controls.zoomSensitivity;
                    m_Distance = glm::clamp(m_Distance, controls.minDistance, controls.maxDistance);
                }
            }
        }
    }

    void EditorCamera::ApplyInertia(float deltaTime)
    {
        if (projectionType == ProjectionType::Orthographic)
        {
            m_AngularVelocity = glm::vec2(0.0f);
            m_PanVelocity = glm::vec2(0.0f);
            m_ZoomVelocity = 0.0f;
            return;
        }

        if (controls.enableInertia && std::abs(m_ZoomVelocity) > 0.001f)
        {
            float zoomDecay = 0.0f;
            float zoomIntegratedDt = 0.0f;
            ComputeExponentialDecay(controls.zoomDamping, deltaTime, zoomDecay, zoomIntegratedDt);

            m_Distance -= m_ZoomVelocity * zoomIntegratedDt * 10.0f;
            m_Distance = glm::clamp(m_Distance, controls.minDistance, controls.maxDistance);

            m_ZoomVelocity *= zoomDecay;
            if (std::abs(m_ZoomVelocity) < 0.001f)
            {
                m_ZoomVelocity = 0.0f;
            }
        }

        if (m_NavigationMode != NavigationMode::Orbit)
        {
            return;
        }

        float inertiaDecay = 0.0f;
        float inertiaIntegratedDt = 0.0f;
        ComputeExponentialDecay(controls.inertiaDamping, deltaTime, inertiaDecay, inertiaIntegratedDt);

        // apply angular inertia
        if (glm::length(m_AngularVelocity) > 0.001f)
        {
            yaw += m_AngularVelocity.x * inertiaIntegratedDt;
            pitch += m_AngularVelocity.y * inertiaIntegratedDt;
            pitch = glm::clamp(pitch, controls.minPitch, controls.maxPitch);

            // dampen angular velocity
            m_AngularVelocity *= inertiaDecay;

            // stop very small velocities
            if (glm::length(m_AngularVelocity) < 0.001f)
            {
                m_AngularVelocity = glm::vec2(0.0f);
            }
        }

        // apply pan inertia
        if (glm::length(m_PanVelocity) > 0.001f)
        {
            const glm::vec3 right = GetRightDirection();
            const glm::vec3 worldUp = glm::vec3(0.0f, 1.0f, 0.0f);

            const float panSpeed = m_Distance;
            const glm::vec3 panVector = right * (-m_PanVelocity.x * panSpeed) + worldUp * (m_PanVelocity.y * panSpeed);

            m_Target += panVector * inertiaIntegratedDt;

            // dampen pan velocity
            m_PanVelocity *= inertiaDecay;

            // stop very small velocities
            if (glm::length(m_PanVelocity) < 0.001f)
            {
                m_PanVelocity = glm::vec2(0.0f);
            }
        }
    }

    void EditorCamera::UpdateCameraPosition(float deltaTime)
    {
        if (m_FocusActive)
        {
            const float dt = glm::clamp(deltaTime, 0.0001f, 0.5f);
            const float blend = 1.0f - std::exp(-m_FocusSpeed * dt);

            if (m_NavigationMode != NavigationMode::Fly)
            {
                m_Target = glm::mix(m_Target, m_FocusTarget, blend);
                m_Distance = glm::mix(m_Distance, m_FocusDistance, blend);

                if (glm::length(m_Target - m_FocusTarget) < 0.001f && std::abs(m_Distance - m_FocusDistance) < 0.001f)
                {
                    m_Target = m_FocusTarget;
                    m_Distance = m_FocusDistance;
                    m_FocusActive = false;
                }
            }
            else
            {
                const glm::vec3 toTarget = m_FocusTarget - position;
                const float toTargetLen = glm::length(toTarget);

                // Move the camera position so that the camera will be at focusDistance from the focus target
                const glm::vec3 desiredPosition = m_FocusTarget - GetForwardDirection() * m_FocusDistance;
                position = glm::mix(position, desiredPosition, blend);

                m_Distance = glm::mix(m_Distance, m_FocusDistance, blend);

                // compute new target and check if we've arrived
                m_Target = position + GetForwardDirection() * glm::max(m_Distance, 1.0f);

                if (glm::length(m_Target - m_FocusTarget) < 0.001f && glm::length(position - desiredPosition) < 0.001f)
                {
                    position = desiredPosition;
                    m_Target = m_FocusTarget;
                    m_Distance = m_FocusDistance;
                    m_FocusActive = false;
                }
            }
        }

        if (m_NavigationMode == NavigationMode::Mode2D)
        {
            position = { m_Target.x, m_Target.y, m_Distance };
            return;
        }

        if (m_NavigationMode == NavigationMode::Fly)
        {
            if (m_AltOrbitActive)
            {
                UpdateSphericalPosition();
            }
            else
            {
                m_Target = position + GetForwardDirection() * glm::max(m_Distance, 1.0f);
            }
            return;
        }

        UpdateSphericalPosition();
    }

    void EditorCamera::UpdateView()
    {
        if (m_NavigationMode == NavigationMode::Mode2D)
        {
            m_View = glm::lookAt(position, { m_Target.x, m_Target.y, 0.0f }, { 0.0f, 1.0f, 0.0f });
            return;
        }

        const glm::vec3 forward = GetForwardDirection();
        const glm::vec3 up = GetUpDirection();
        m_View = glm::lookAt(position, position + forward, up);
    }

    glm::vec3 EditorCamera::GetUpDirection() const
    {
        if (m_NavigationMode == NavigationMode::Mode2D)
        {
            return { 0.0f, 1.0f, 0.0f };
        }

        return glm::normalize(glm::cross(GetRightDirection(), GetForwardDirection()));
    }

    glm::vec3 EditorCamera::GetRightDirection() const
    {
        if (m_NavigationMode == NavigationMode::Mode2D)
        {
            return { 1.0f, 0.0f, 0.0f };
        }

        return glm::normalize(glm::vec3(std::sin(yaw), 0.0f, -std::cos(yaw)));
    }

    glm::vec3 EditorCamera::GetForwardDirection() const
    {
        if (m_NavigationMode == NavigationMode::Mode2D)
        {
            return { 0.0f, 0.0f, -1.0f };
        }

        const float cp = std::cos(pitch);
        const float sp = std::sin(pitch);
        const float cy = std::cos(yaw);
        const float sy = std::sin(yaw);
        return glm::normalize(glm::vec3(-cp * cy, -sp, -cp * sy));
    }
}
