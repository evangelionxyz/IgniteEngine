// Copyright (c) 2026 Evangelion Manuhutu

#pragma once
#ifndef IGN_DEBUG_RENDERER_HPP
#define IGN_DEBUG_RENDERER_HPP

#include "ignite/core/base.hpp"
#include "ignite/math/aabb.hpp"

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include <cstdint>
#include <mutex>
#include <string>
#include <vector>

namespace ignite
{
    class Renderer2D;
    class Font;

    struct IGN_API DebugLineCommand
    {
        glm::vec3 start{ 0.0f };
        glm::vec3 end{ 0.0f };
        glm::vec4 color{ 1.0f };
        float duration = 0.0f;
        bool persistent = false;
    };

    struct IGN_API DebugTextCommand
    {
        std::string text;
        glm::vec3 position{ 0.0f };
        glm::vec4 color{ 1.0f };
        float scale = 1.0f;
        float duration = 0.0f;
        bool persistent = false;
        bool isScreenSpace = false;
    };

    struct DebugRendererSettings
    {
    };

    class IGN_API DebugRenderer
    {
    public:
        DebugRenderer() = default;
        ~DebugRenderer() = default;

        void Draw(const DebugRendererSettings &) {}

        void DrawLine(const glm::vec3 &start, const glm::vec3 &end, const glm::vec4 &color = glm::vec4(1.0f), float duration = 0.0f, bool persistent = false);
        void DrawRay(const glm::vec3 &origin, const glm::vec3 &direction, float length = 1.0f, const glm::vec4 &color = glm::vec4(1.0f), float duration = 0.0f, bool persistent = false);
        void DrawBox(const glm::vec3 &center, const glm::vec3 &halfExtents, const glm::quat &rotation = glm::quat(1.0f, 0.0f, 0.0f, 0.0f), const glm::vec4 &color = glm::vec4(1.0f), float duration = 0.0f, bool persistent = false);
        void DrawAABB(const AABB &aabb, const glm::vec4 &color = glm::vec4(1.0f), float duration = 0.0f, bool persistent = false);
        void DrawWireSphere(const glm::vec3 &center, float radius, const glm::vec4 &color = glm::vec4(1.0f), int segments = 16, float duration = 0.0f, bool persistent = false);
        void DrawCircle(const glm::vec3 &center, const glm::vec3 &normal, float radius, const glm::vec4 &color = glm::vec4(1.0f), int segments = 24, float duration = 0.0f, bool persistent = false);
        void DrawCapsule(const glm::vec3 &center, float halfHeight, float radius, const glm::quat &rotation = glm::quat(1.0f, 0.0f, 0.0f, 0.0f), const glm::vec4 &color = glm::vec4(1.0f), int segments = 16, float duration = 0.0f, bool persistent = false);
        void DrawCone(const glm::vec3 &apex, const glm::vec3 &direction, float length, float angleRadians, const glm::vec4 &color = glm::vec4(1.0f), int segments = 16, float duration = 0.0f, bool persistent = false);
        void DrawFrustum(const glm::mat4 &invViewProj, const glm::vec4 &color = glm::vec4(1.0f), float duration = 0.0f, bool persistent = false);
        void DrawArrow(const glm::vec3 &start, const glm::vec3 &end, float headSize = 0.2f, const glm::vec4 &color = glm::vec4(1.0f), float duration = 0.0f, bool persistent = false);

        void DrawText3D(const std::string &text, const glm::vec3 &worldPos, const glm::vec4 &color = glm::vec4(1.0f), float scale = 1.0f, float duration = 0.0f, bool persistent = false);
        void DrawText2D(const std::string &text, const glm::vec2 &screenPos, const glm::vec4 &color = glm::vec4(1.0f), float scale = 1.0f, float duration = 0.0f, bool persistent = false);

        void Update(float dt);
        void BeginFrame();
        void ClearPersistent();
        void ClearAll();

        size_t GetLineCount() const;
        size_t GetTextCount() const;

        void Flush(Renderer2D &renderer2D, const std::shared_ptr<Font> &font, const glm::vec3 &cameraPos) const;

    private:
        void AddLineLocked(const glm::vec3 &start, const glm::vec3 &end, const glm::vec4 &color, float duration, bool persistent);

        mutable std::mutex m_Mutex;
        std::vector<DebugLineCommand> m_FrameLines;
        std::vector<DebugLineCommand> m_PersistentLines;
        std::vector<DebugTextCommand> m_FrameTexts;
        std::vector<DebugTextCommand> m_PersistentTexts;
    };
}

#endif
