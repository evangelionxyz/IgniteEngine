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
        uint64_t vramBudgetBytes = 1024ull * 1024ull * 1024ull;
        uint32_t maxUploadsPerFrame = 4;
        uint64_t maxUploadBytesPerFrame = 16ull * 1024ull * 1024ull;
        uint32_t maxConcurrentDiskReads = 4;
        uint32_t demoteAfterUnseenFrames = 120;
        uint32_t minFramesBetweenResChanges = 30;
        uint32_t maxUncompressedDimension = 2048;
        float mipDistanceScale = 8.0f;
    };

    class IGN_API TextureStreamer
    {
    public:
        static void SetConfig(const TextureStreamerConfig &config);
        static const TextureStreamerConfig &GetConfig();

        static void RequestTexture(const Ref<Texture> &texture, float distanceToCamera, float screenCoverage = 1.0f);
        static void ProcessFrame();
        static void ResetForTest();

        static bool HasTrackedTextures();
        static uint64_t GetTrackedVRAMBytes();
        static uint32_t GetResidentTextureCount();
        static uint32_t GetPendingPromotionCount();
        static uint32_t GetInFlightDiskReadCount();
        static uint64_t GetEvictionCount();

    private:
        struct TrackedEntry
        {
            WeakRef<Texture> texture;
            float minDistance = 1e9f;
            float maxScreenCoverage = 0.0f;
            float priority = 0.0f;
            uint32_t desiredMipOffset = 0;
            uint64_t lastRequestedFrame = 0;
            uint64_t lastResChangeFrame = 0;
            uint64_t estimatedBytes = 0;
        };

        static TextureStreamerConfig s_Config;
        static std::unordered_map<Texture *, TrackedEntry> s_Tracked;
        static uint64_t s_FrameCounter;
        static uint64_t s_EvictionCount;
        static uint32_t s_PendingPromotionCount;
        static uint32_t s_InFlightDiskReadCount;
    };
}

#endif
