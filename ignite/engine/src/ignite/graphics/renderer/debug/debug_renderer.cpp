// Copyright (c) 2026 Evangelion Manuhutu

#include "ignite_pch.hpp"
#include "debug_renderer.hpp"

#include "ignite/graphics/renderer/renderer_2d.hpp"
#include "ignite/graphics/font.hpp"

#include <glm/gtc/constants.hpp>
#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <array>
#include <cmath>

namespace ignite
{
    namespace
    {
        void BuildBasisFromNormal(const glm::vec3 &normal, glm::vec3 &outRight, glm::vec3 &outForward)
        {
            const glm::vec3 n = glm::length(normal) > 1e-5f ? glm::normalize(normal) : glm::vec3(0.0f, 1.0f, 0.0f);
            const glm::vec3 up = (std::abs(n.y) < 0.99f) ? glm::vec3(0.0f, 1.0f, 0.0f) : glm::vec3(1.0f, 0.0f, 0.0f);
            outRight = glm::normalize(glm::cross(up, n));
            outForward = glm::normalize(glm::cross(n, outRight));
        }
    }

    void DebugRenderer::AddLineLocked(const glm::vec3 &start, const glm::vec3 &end, const glm::vec4 &color, float duration, bool persistent)
    {
        DebugLineCommand cmd;
        cmd.start = start;
        cmd.end = end;
        cmd.color = color;
        cmd.duration = duration;
        cmd.persistent = persistent || (duration > 0.0f);
        if (cmd.persistent)
            m_PersistentLines.push_back(cmd);
        else
            m_FrameLines.push_back(cmd);
    }

    void DebugRenderer::DrawLine(const glm::vec3 &start, const glm::vec3 &end, const glm::vec4 &color, float duration, bool persistent)
    {
        std::lock_guard<std::mutex> lock(m_Mutex);
        AddLineLocked(start, end, color, duration, persistent);
    }

    void DebugRenderer::DrawRay(const glm::vec3 &origin, const glm::vec3 &direction, float length, const glm::vec4 &color, float duration, bool persistent)
    {
        const glm::vec3 dir = glm::length(direction) > 1e-6f ? glm::normalize(direction) : glm::vec3(0.0f, 0.0f, 1.0f);
        DrawLine(origin, origin + dir * length, color, duration, persistent);
    }

    void DebugRenderer::DrawBox(const glm::vec3 &center, const glm::vec3 &halfExtents, const glm::quat &rotation, const glm::vec4 &color, float duration, bool persistent)
    {
        static constexpr std::array<glm::vec3, 8> kSigns = {
            glm::vec3(-1.0f, -1.0f, -1.0f), glm::vec3( 1.0f, -1.0f, -1.0f),
            glm::vec3( 1.0f,  1.0f, -1.0f), glm::vec3(-1.0f,  1.0f, -1.0f),
            glm::vec3(-1.0f, -1.0f,  1.0f), glm::vec3( 1.0f, -1.0f,  1.0f),
            glm::vec3( 1.0f,  1.0f,  1.0f), glm::vec3(-1.0f,  1.0f,  1.0f)
        };
        static constexpr int kEdges[12][2] = {
            {0,1}, {1,2}, {2,3}, {3,0},
            {4,5}, {5,6}, {6,7}, {7,4},
            {0,4}, {1,5}, {2,6}, {3,7}
        };

        std::array<glm::vec3, 8> corners{};
        for (int i = 0; i < 8; ++i)
            corners[i] = center + (rotation * (kSigns[i] * halfExtents));

        std::lock_guard<std::mutex> lock(m_Mutex);
        for (const auto &e : kEdges)
            AddLineLocked(corners[e[0]], corners[e[1]], color, duration, persistent);
    }

    void DebugRenderer::DrawAABB(const AABB &aabb, const glm::vec4 &color, float duration, bool persistent)
    {
        if (aabb.max.x < aabb.min.x || aabb.max.y < aabb.min.y || aabb.max.z < aabb.min.z)
            return;
        DrawBox(aabb.GetCenter(), aabb.GetSize() * 0.5f, glm::quat(1.0f, 0.0f, 0.0f, 0.0f), color, duration, persistent);
    }

    void DebugRenderer::DrawWireSphere(const glm::vec3 &center, float radius, const glm::vec4 &color, int segments, float duration, bool persistent)
    {
        const int segs = std::max(6, segments);
        const float step = glm::two_pi<float>() / static_cast<float>(segs);

        std::lock_guard<std::mutex> lock(m_Mutex);
        for (int i = 0; i < segs; ++i)
        {
            const float a0 = static_cast<float>(i) * step;
            const float a1 = static_cast<float>(i + 1) * step;
            const float c0 = std::cos(a0) * radius;
            const float s0 = std::sin(a0) * radius;
            const float c1 = std::cos(a1) * radius;
            const float s1 = std::sin(a1) * radius;

            AddLineLocked(center + glm::vec3(c0, s0, 0.0f), center + glm::vec3(c1, s1, 0.0f), color, duration, persistent);
            AddLineLocked(center + glm::vec3(c0, 0.0f, s0), center + glm::vec3(c1, 0.0f, s1), color, duration, persistent);
            AddLineLocked(center + glm::vec3(0.0f, c0, s0), center + glm::vec3(0.0f, c1, s1), color, duration, persistent);
        }
    }

    void DebugRenderer::DrawCircle(const glm::vec3 &center, const glm::vec3 &normal, float radius, const glm::vec4 &color, int segments, float duration, bool persistent)
    {
        const int segs = std::max(6, segments);
        const float step = glm::two_pi<float>() / static_cast<float>(segs);
        glm::vec3 right, forward;
        BuildBasisFromNormal(normal, right, forward);

        std::lock_guard<std::mutex> lock(m_Mutex);
        for (int i = 0; i < segs; ++i)
        {
            const float a0 = static_cast<float>(i) * step;
            const float a1 = static_cast<float>(i + 1) * step;
            const glm::vec3 p0 = center + (right * std::cos(a0) + forward * std::sin(a0)) * radius;
            const glm::vec3 p1 = center + (right * std::cos(a1) + forward * std::sin(a1)) * radius;
            AddLineLocked(p0, p1, color, duration, persistent);
        }
    }

    void DebugRenderer::DrawCapsule(const glm::vec3 &center, float halfHeight, float radius, const glm::quat &rotation, const glm::vec4 &color, int segments, float duration, bool persistent)
    {
        const int segs = std::max(8, segments);
        const float step = glm::two_pi<float>() / static_cast<float>(segs);
        const glm::vec3 axisY = rotation * glm::vec3(0.0f, 1.0f, 0.0f);
        const glm::vec3 axisX = rotation * glm::vec3(1.0f, 0.0f, 0.0f);
        const glm::vec3 axisZ = rotation * glm::vec3(0.0f, 0.0f, 1.0f);
        const glm::vec3 topCenter = center + axisY * halfHeight;
        const glm::vec3 botCenter = center - axisY * halfHeight;

        std::lock_guard<std::mutex> lock(m_Mutex);
        for (int i = 0; i < segs; ++i)
        {
            const float a0 = static_cast<float>(i) * step;
            const float a1 = static_cast<float>(i + 1) * step;
            const glm::vec3 r0 = (axisX * std::cos(a0) + axisZ * std::sin(a0)) * radius;
            const glm::vec3 r1 = (axisX * std::cos(a1) + axisZ * std::sin(a1)) * radius;
            AddLineLocked(topCenter + r0, topCenter + r1, color, duration, persistent);
            AddLineLocked(botCenter + r0, botCenter + r1, color, duration, persistent);
        }

        for (int k = 0; k < 4; ++k)
        {
            const float a = static_cast<float>(k) * glm::half_pi<float>();
            const glm::vec3 radial = (axisX * std::cos(a) + axisZ * std::sin(a)) * radius;
            AddLineLocked(botCenter + radial, topCenter + radial, color, duration, persistent);
        }

        const int halfSegs = segs / 2;
        const float halfStep = glm::pi<float>() / static_cast<float>(halfSegs);
        for (int i = 0; i < halfSegs; ++i)
        {
            const float a0 = static_cast<float>(i) * halfStep;
            const float a1 = static_cast<float>(i + 1) * halfStep;
            AddLineLocked(
                topCenter + (axisX * std::cos(a0) + axisY * std::sin(a0)) * radius,
                topCenter + (axisX * std::cos(a1) + axisY * std::sin(a1)) * radius,
                color, duration, persistent);
            AddLineLocked(
                topCenter + (axisZ * std::cos(a0) + axisY * std::sin(a0)) * radius,
                topCenter + (axisZ * std::cos(a1) + axisY * std::sin(a1)) * radius,
                color, duration, persistent);
            AddLineLocked(
                botCenter + (axisX * std::cos(a0) - axisY * std::sin(a0)) * radius,
                botCenter + (axisX * std::cos(a1) - axisY * std::sin(a1)) * radius,
                color, duration, persistent);
            AddLineLocked(
                botCenter + (axisZ * std::cos(a0) - axisY * std::sin(a0)) * radius,
                botCenter + (axisZ * std::cos(a1) - axisY * std::sin(a1)) * radius,
                color, duration, persistent);
        }
    }

    void DebugRenderer::DrawCone(const glm::vec3 &apex, const glm::vec3 &direction, float length, float angleRadians, const glm::vec4 &color, int segments, float duration, bool persistent)
    {
        const int segs = std::max(8, segments);
        const glm::vec3 dir = glm::length(direction) > 1e-5f ? glm::normalize(direction) : glm::vec3(0.0f, 0.0f, 1.0f);
        const glm::vec3 baseCenter = apex + dir * length;
        const float radius = std::tan(std::clamp(angleRadians, 0.01f, 1.45f)) * length;
        glm::vec3 right, forward;
        BuildBasisFromNormal(dir, right, forward);

        const float step = glm::two_pi<float>() / static_cast<float>(segs);
        std::lock_guard<std::mutex> lock(m_Mutex);
        for (int i = 0; i < segs; ++i)
        {
            const float a0 = static_cast<float>(i) * step;
            const float a1 = static_cast<float>(i + 1) * step;
            const glm::vec3 p0 = baseCenter + (right * std::cos(a0) + forward * std::sin(a0)) * radius;
            const glm::vec3 p1 = baseCenter + (right * std::cos(a1) + forward * std::sin(a1)) * radius;
            AddLineLocked(p0, p1, color, duration, persistent);
            if (i % std::max(1, segs / 4) == 0)
                AddLineLocked(apex, p0, color, duration, persistent);
        }
    }

    void DebugRenderer::DrawFrustum(const glm::mat4 &invViewProj, const glm::vec4 &color, float duration, bool persistent)
    {
        static constexpr std::array<glm::vec3, 8> kNdcCorners = {
            glm::vec3(-1.0f, -1.0f, 0.0f), glm::vec3( 1.0f, -1.0f, 0.0f),
            glm::vec3( 1.0f,  1.0f, 0.0f), glm::vec3(-1.0f,  1.0f, 0.0f),
            glm::vec3(-1.0f, -1.0f, 1.0f), glm::vec3( 1.0f, -1.0f, 1.0f),
            glm::vec3( 1.0f,  1.0f, 1.0f), glm::vec3(-1.0f,  1.0f, 1.0f)
        };
        static constexpr int kEdges[12][2] = {
            {0,1}, {1,2}, {2,3}, {3,0},
            {4,5}, {5,6}, {6,7}, {7,4},
            {0,4}, {1,5}, {2,6}, {3,7}
        };

        std::array<glm::vec3, 8> corners{};
        for (int i = 0; i < 8; ++i)
        {
            glm::vec4 wp = invViewProj * glm::vec4(kNdcCorners[i], 1.0f);
            if (std::abs(wp.w) > 1e-6f)
                wp /= wp.w;
            corners[i] = glm::vec3(wp);
        }

        std::lock_guard<std::mutex> lock(m_Mutex);
        for (const auto &e : kEdges)
            AddLineLocked(corners[e[0]], corners[e[1]], color, duration, persistent);
    }

    void DebugRenderer::DrawArrow(const glm::vec3 &start, const glm::vec3 &end, float headSize, const glm::vec4 &color, float duration, bool persistent)
    {
        const glm::vec3 diff = end - start;
        const float len = glm::length(diff);
        if (len <= 1e-6f)
            return;

        const glm::vec3 dir = diff / len;
        glm::vec3 right, up;
        BuildBasisFromNormal(dir, right, up);
        const glm::vec3 base = end - dir * std::min(headSize, len * 0.5f);
        const float wing = std::min(headSize, len * 0.5f) * 0.5f;

        std::lock_guard<std::mutex> lock(m_Mutex);
        AddLineLocked(start, end, color, duration, persistent);
        AddLineLocked(end, base + right * wing, color, duration, persistent);
        AddLineLocked(end, base - right * wing, color, duration, persistent);
        AddLineLocked(end, base + up * wing, color, duration, persistent);
        AddLineLocked(end, base - up * wing, color, duration, persistent);
    }

    void DebugRenderer::DrawText3D(const std::string &text, const glm::vec3 &worldPos, const glm::vec4 &color, float scale, float duration, bool persistent)
    {
        if (text.empty())
            return;
        std::lock_guard<std::mutex> lock(m_Mutex);
        DebugTextCommand cmd;
        cmd.text = text;
        cmd.position = worldPos;
        cmd.color = color;
        cmd.scale = scale;
        cmd.duration = duration;
        cmd.persistent = persistent || (duration > 0.0f);
        cmd.isScreenSpace = false;
        if (cmd.persistent)
            m_PersistentTexts.push_back(std::move(cmd));
        else
            m_FrameTexts.push_back(std::move(cmd));
    }

    void DebugRenderer::DrawText2D(const std::string &text, const glm::vec2 &screenPos, const glm::vec4 &color, float scale, float duration, bool persistent)
    {
        if (text.empty())
            return;
        std::lock_guard<std::mutex> lock(m_Mutex);
        DebugTextCommand cmd;
        cmd.text = text;
        cmd.position = glm::vec3(screenPos, 0.0f);
        cmd.color = color;
        cmd.scale = scale;
        cmd.duration = duration;
        cmd.persistent = persistent || (duration > 0.0f);
        cmd.isScreenSpace = true;
        if (cmd.persistent)
            m_PersistentTexts.push_back(std::move(cmd));
        else
            m_FrameTexts.push_back(std::move(cmd));
    }

    void DebugRenderer::Update(float dt)
    {
        std::lock_guard<std::mutex> lock(m_Mutex);
        auto tickList = [dt](auto &vec)
        {
            for (auto it = vec.begin(); it != vec.end();)
            {
                if (it->duration > 0.0f)
                {
                    it->duration -= dt;
                    if (it->duration <= 0.0f)
                    {
                        it = vec.erase(it);
                        continue;
                    }
                }
                ++it;
            }
        };
        tickList(m_PersistentLines);
        tickList(m_PersistentTexts);
    }

    void DebugRenderer::BeginFrame()
    {
        std::lock_guard<std::mutex> lock(m_Mutex);
        m_FrameLines.clear();
        m_FrameTexts.clear();
    }

    void DebugRenderer::ClearPersistent()
    {
        std::lock_guard<std::mutex> lock(m_Mutex);
        m_PersistentLines.clear();
        m_PersistentTexts.clear();
    }

    void DebugRenderer::ClearAll()
    {
        std::lock_guard<std::mutex> lock(m_Mutex);
        m_FrameLines.clear();
        m_PersistentLines.clear();
        m_FrameTexts.clear();
        m_PersistentTexts.clear();
    }

    size_t DebugRenderer::GetLineCount() const
    {
        std::lock_guard<std::mutex> lock(m_Mutex);
        return m_FrameLines.size() + m_PersistentLines.size();
    }

    size_t DebugRenderer::GetTextCount() const
    {
        std::lock_guard<std::mutex> lock(m_Mutex);
        return m_FrameTexts.size() + m_PersistentTexts.size();
    }

    void DebugRenderer::Flush(Renderer2D &renderer2D, const Ref<Font> &font, const glm::vec3 &cameraPos) const
    {
        std::vector<DebugLineCommand> lines;
        std::vector<DebugTextCommand> texts;
        {
            std::lock_guard<std::mutex> lock(m_Mutex);
            lines.reserve(m_FrameLines.size() + m_PersistentLines.size());
            lines.insert(lines.end(), m_FrameLines.begin(), m_FrameLines.end());
            lines.insert(lines.end(), m_PersistentLines.begin(), m_PersistentLines.end());

            texts.reserve(m_FrameTexts.size() + m_PersistentTexts.size());
            for (const auto &t : m_FrameTexts)
                texts.push_back(t);
            for (const auto &t : m_PersistentTexts)
                texts.push_back(t);
        }

        for (const auto &line : lines)
        {
            renderer2D.DrawLine(line.start, line.end, line.color);
        }

        if (font && !texts.empty())
        {
            for (const auto &txt : texts)
            {
                if (txt.isScreenSpace)
                    continue;

                glm::vec3 toCam = cameraPos - txt.position;
                toCam.y = 0.0f;
                const float len = glm::length(toCam);
                glm::mat4 tr = glm::translate(glm::mat4(1.0f), txt.position);
                if (len > 1e-4f)
                {
                    const float yaw = std::atan2(toCam.x, toCam.z);
                    tr = glm::rotate(tr, yaw, glm::vec3(0.0f, 1.0f, 0.0f));
                }
                tr = glm::scale(tr, glm::vec3(txt.scale * 0.01f));
                renderer2D.DrawString(txt.text, font, txt.color, tr, 0.0f, 0.0f);
            }
        }
    }
}
