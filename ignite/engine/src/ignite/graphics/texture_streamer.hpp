// Copyright (c) 2026 Evangelion Manuhutu
#pragma once
#ifndef IGN_TEXTURE_STREAMER_HPP
#define IGN_TEXTURE_STREAMER_HPP

#include "ignite/core/base.hpp"
#include "ignite/graphics/texture.hpp"

#include <cstdint>
#include <unordered_map>

namespace ignite
{
    struct TextureStreamerConfig
    {
        uint64_t vramBudgetBytes = 256 * 1024 * 1024;
        uint32_t maxUploadsPerFrame = 4;
        uint64_t maxUploadBytesPerFrame = 16 * 1024 * 1024;
    };

    class IGN_API TextureStreamer
    {
    public:
        static void SetConfig(const TextureStreamerConfig &config);
        static const TextureStreamerConfig &GetConfig();

        static void RequestTexture(const Ref<Texture> &texture, float distanceToCamera);
        static void ProcessFrame();
        static uint64_t GetTrackedVRAMBytes();

    private:
        struct TrackedEntry
        {
            WeakRef<Texture> texture;
            float minDistance = 1e9f;
            uint64_t estimatedBytes = 0;
        };

        static TextureStreamerConfig s_Config;
        static std::unordered_map<Texture *, TrackedEntry> s_Tracked;
    };
}

#endif
