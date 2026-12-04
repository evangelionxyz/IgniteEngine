// Copyright (c) 2026 Evangelion Manuhutu
#include "ignite_pch.hpp"
#include "texture_streamer.hpp"

#include <algorithm>

namespace ignite
{
    TextureStreamerConfig TextureStreamer::s_Config;
    std::unordered_map<Texture *, TextureStreamer::TrackedEntry> TextureStreamer::s_Tracked;

    void TextureStreamer::SetConfig(const TextureStreamerConfig &config)
    {
        s_Config = config;
    }

    const TextureStreamerConfig &TextureStreamer::GetConfig()
    {
        return s_Config;
    }

    void TextureStreamer::RequestTexture(const Ref<Texture> &texture, float distanceToCamera)
    {
        if (!texture)
            return;

        auto &entry = s_Tracked[texture.get()];
        entry.texture = texture;
        entry.minDistance = std::min(entry.minDistance, distanceToCamera);
        const uint64_t w = std::max(1, texture->GetWidth());
        const uint64_t h = std::max(1, texture->GetHeight());
        entry.estimatedBytes = w * h * 4ull;

        if (!texture->IsReady() && !texture->GetHandle())
        {
            Texture::SubmitAsyncUpload(texture);
        }
    }

    void TextureStreamer::ProcessFrame()
    {
        for (auto it = s_Tracked.begin(); it != s_Tracked.end();)
        {
            if (it->second.texture.expired())
            {
                it = s_Tracked.erase(it);
            }
            else
            {
                it->second.minDistance = 1e9f;
                ++it;
            }
        }

        Texture::ProcessAsyncUploads(s_Config.maxUploadsPerFrame, s_Config.maxUploadBytesPerFrame);
    }

    uint64_t TextureStreamer::GetTrackedVRAMBytes()
    {
        uint64_t total = 0;
        for (const auto &[ptr, entry] : s_Tracked)
        {
            (void)ptr;
            if (auto tex = entry.texture.lock(); tex && tex->IsReady())
            {
                total += entry.estimatedBytes;
            }
        }
        return total;
    }
}
