// Copyright (c) 2026 Evangelion Manuhutu

#include "ignite_pch.hpp"

#include "animation_2d.hpp"
#include "ignite/core/logger.hpp"
#include "ignite/serializer/serializer.hpp"

#include <glm/glm.hpp>

namespace ignite
{
    bool Animation2D::OnUpdate(float deltaTime)
    {
        if (frames.empty())
            return false;

        const float frameDuration = (fps > 0.0f) ? (1.0f / fps) : 1.0f;
        elapsed += deltaTime;

        if (elapsed >= frameDuration)
        {
            elapsed -= frameDuration;
            const int prevFrame = currentFrame;
            currentFrame++;

            if (currentFrame >= static_cast<int>(frames.size()))
            {
                if (loop)
                    currentFrame = 0;
                else
                {
                    currentFrame = static_cast<int>(frames.size()) - 1;
                    elapsed = 0.0f;
                }
            }

            return currentFrame != prevFrame;
        }

        return false;
    }

    const Animation2D::Frame &Animation2D::GetCurrentFrame() const
    {
        static const Frame kDefault {};
        if (frames.empty())
            return kDefault;

        const int clamped = std::max(0, std::min(currentFrame, static_cast<int>(frames.size()) - 1));
        return frames[static_cast<size_t>(clamped)];
    }

    float Animation2D::GetNormalizedTime() const
    {
        if (frames.empty() || fps <= 0.0f)
            return 0.0f;

        const float totalDuration = static_cast<float>(frames.size()) / fps;
        const float elapsed_total = (static_cast<float>(currentFrame) / fps) + elapsed;
        return std::min(elapsed_total / totalDuration, 1.0f);
    }

    bool Animation2D::Serialize(const std::filesystem::path &filepath)
    {
        Serializer sr(filepath);
        sr.BeginMap();
        sr.BeginMap("Animation2D");
        sr.AddKeyValue("Name", name);
        sr.AddKeyValue("TextureHandle", static_cast<uint64_t>(textureHandle));
        sr.AddKeyValue("FPS", fps);
        sr.AddKeyValue("Loop", loop);

        sr.BeginSequence("Frames");
        for (const auto &f : frames)
        {
            sr.BeginMap();
            sr.AddKeyValue("UV0", f.uv0);
            sr.AddKeyValue("UV1", f.uv1);
            sr.EndMap();
        }
        sr.EndSequence();

        sr.EndMap(); // Animation2D
        sr.EndMap(); // root

        const bool ok = sr.SerializeBinary(AssetType::Animation2D, handle, 1, true);
        if (!ok)
        {
            LOG_ERROR("[Animation2D] Failed to serialize to {}", filepath.string());
            return false;
        }
        SetDirtyFlag(false);
        LOG_INFO("[Animation2D] Serialized to {}", filepath.string());
        return true;
    }

    Ref<Animation2D> Animation2D::Deserialize(const std::filesystem::path &filepath)
    {
        const JsonNode root = Serializer::Deserialize(filepath);
        if (!root)
        {
            return nullptr;
        }

        const JsonNode node = root["Animation2D"];
        if (!node)
            return nullptr;

        auto anim = CreateRef<Animation2D>();

        if (auto n = node["Name"])          anim->name = n.as<std::string>();
        if (auto n = node["TextureHandle"]) anim->textureHandle = AssetHandle(n.as<uint64_t>());
        if (auto n = node["FPS"])           anim->fps = n.as<float>();
        if (auto n = node["Loop"])          anim->loop = n.as<bool>();

        if (const JsonNode framesNode = node["Frames"]; framesNode && framesNode.IsSequence())
        {
            for (const JsonNode &frameNode : framesNode)
            {
                Frame f;
                if (auto uv0 = frameNode["UV0"]; uv0 && uv0.IsSequence() && uv0.size() == 2)
                    f.uv0 = { uv0[0].as<float>(), uv0[1].as<float>() };
                if (auto uv1 = frameNode["UV1"]; uv1 && uv1.IsSequence() && uv1.size() == 2)
                    f.uv1 = { uv1[0].as<float>(), uv1[1].as<float>() };
                anim->frames.push_back(f);
            }
        }

        anim->SetDirtyFlag(false);
        anim->SetReadyFlag(true);
        return anim;
    }

    Ref<Animation2D> Animation2D::Create(const std::string &_name)
    {
        auto anim = CreateRef<Animation2D>(_name);
        anim->SetReadyFlag(true);
        return anim;
    }
}
