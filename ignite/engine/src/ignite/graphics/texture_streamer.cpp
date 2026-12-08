// Copyright (c) 2026 Evangelion Manuhutu
#include "ignite_pch.hpp"
#include "texture_streamer.hpp"

#include <algorithm>
#include <cmath>
#include <vector>

namespace ignite
{
    TextureStreamerConfig TextureStreamer::s_Config;
    std::unordered_map<Texture *, TextureStreamer::TrackedEntry> TextureStreamer::s_Tracked;
    uint64_t TextureStreamer::s_FrameCounter = 0;
    uint64_t TextureStreamer::s_EvictionCount = 0;
    uint32_t TextureStreamer::s_PendingPromotionCount = 0;

    void TextureStreamer::SetConfig(const TextureStreamerConfig &config)
    {
        s_Config = config;
    }

    const TextureStreamerConfig &TextureStreamer::GetConfig()
    {
        return s_Config;
    }

    void TextureStreamer::ResetForTest()
    {
        s_Tracked.clear();
        s_FrameCounter = 0;
        s_EvictionCount = 0;
        s_PendingPromotionCount = 0;
        s_Config = TextureStreamerConfig{};
    }

    void TextureStreamer::RequestTexture(const Ref<Texture> &texture, float distanceToCamera, float screenCoverage)
    {
        if (!texture)
            return;

        if (!texture->IsStreamingEnabled() && texture->GetTailMipOffset() == 0)
        {
            texture->InitializeStreamingMetadata();
        }

        const float dist = std::max(distanceToCamera, 0.1f);
        const float coverage = std::max(screenCoverage, 0.01f);
        const float priority = coverage / dist;

        const float mipScale = std::max(s_Config.mipDistanceScale, 0.5f);
        const uint32_t rawTargetMip = static_cast<uint32_t>(std::max(0.0f, std::floor(std::log2(std::max(1.0f, dist / mipScale)))));
        const uint32_t targetMip = std::min(rawTargetMip, texture->GetTailMipOffset());

        auto &entry = s_Tracked[texture.get()];
        entry.texture = texture;
        entry.minDistance = std::min(entry.minDistance, dist);
        entry.maxScreenCoverage = std::max(entry.maxScreenCoverage, coverage);
        entry.priority = std::max(entry.priority, priority);
        entry.desiredMipOffset = (entry.lastRequestedFrame == s_FrameCounter)
            ? std::min(entry.desiredMipOffset, targetMip)
            : targetMip;
        entry.lastRequestedFrame = s_FrameCounter;
        entry.estimatedBytes = texture->CalculateEstimatedGPUBytes(texture->GetResidentMipOffset());
        texture->SetDesiredMipOffset(entry.desiredMipOffset);

        if (!texture->IsReady() && !texture->GetHandle() && !texture->IsUploadQueued() && texture->HasPendingCpuData())
        {
            Texture::SubmitAsyncUpload(texture);
        }
    }

    void TextureStreamer::ProcessFrame()
    {
        ++s_FrameCounter;
        s_PendingPromotionCount = 0;

        struct Candidate
        {
            Texture *key = nullptr;
            Ref<Texture> tex;
            float priority = 0.0f;
            float minDistance = 1e9f;
            uint64_t lastRequestedFrame = 0;
            uint32_t desiredMip = 0;
        };

        std::vector<Candidate> active;
        active.reserve(s_Tracked.size());

        uint64_t totalVRAM = 0;
        for (auto it = s_Tracked.begin(); it != s_Tracked.end();)
        {
            Ref<Texture> tex = it->second.texture.lock();
            if (!tex)
            {
                it = s_Tracked.erase(it);
                continue;
            }

            if (tex->GetEstimatedGPUBytes() == 0)
            {
                tex->InitializeStreamingMetadata();
            }
            it->second.estimatedBytes = tex->GetEstimatedGPUBytes();
            totalVRAM += it->second.estimatedBytes;

            if (tex->GetResidentMipOffset() > it->second.desiredMipOffset)
            {
                ++s_PendingPromotionCount;
            }

            active.push_back({ it->first, tex, it->second.priority, it->second.minDistance, it->second.lastRequestedFrame, it->second.desiredMipOffset });
            ++it;
        }

        // 1. Evict / demote lowest-priority & farthest textures back to tail mip if over VRAM budget
        if (totalVRAM > s_Config.vramBudgetBytes && !active.empty())
        {
            std::vector<Candidate> evictOrder = active;
            std::sort(evictOrder.begin(), evictOrder.end(), [](const Candidate &a, const Candidate &b)
            {
                if (a.lastRequestedFrame != b.lastRequestedFrame)
                    return a.lastRequestedFrame < b.lastRequestedFrame; // LRU first
                return a.priority < b.priority; // lowest priority first
            });

            for (const Candidate &c : evictOrder)
            {
                if (totalVRAM <= s_Config.vramBudgetBytes)
                    break;
                if (!c.tex->IsReady())
                    continue;

                const uint32_t tailMip = c.tex->GetTailMipOffset();
                if (c.tex->GetResidentMipOffset() < tailMip)
                {
                    const uint64_t beforeBytes = c.tex->GetEstimatedGPUBytes();
                    if (c.tex->SetResidentMipOffset(tailMip))
                    {
                        const uint64_t afterBytes = c.tex->GetEstimatedGPUBytes();
                        totalVRAM = (totalVRAM >= (beforeBytes - afterBytes)) ? (totalVRAM - (beforeBytes - afterBytes)) : 0;
                        s_Tracked[c.key].estimatedBytes = afterBytes;
                        ++s_EvictionCount;
                    }
                }
            }
        }

        // 2. Promote highest-priority textures up to per-frame caps
        std::sort(active.begin(), active.end(), [](const Candidate &a, const Candidate &b)
        {
            return a.priority > b.priority;
        });

        uint32_t promotionsThisFrame = 0;
        uint64_t bytesThisFrame = 0;
        for (const Candidate &c : active)
        {
            if (promotionsThisFrame >= s_Config.maxUploadsPerFrame)
                break;
            if (!c.tex->IsReady())
                continue;

            const uint32_t curMip = c.tex->GetResidentMipOffset();
            if (curMip <= c.desiredMip)
                continue;

            const uint64_t curBytes = c.tex->GetEstimatedGPUBytes();
            const uint64_t nextBytes = c.tex->CalculateEstimatedGPUBytes(c.desiredMip);
            const uint64_t deltaBytes = (nextBytes > curBytes) ? (nextBytes - curBytes) : 0;
            if (promotionsThisFrame > 0 && bytesThisFrame + deltaBytes > s_Config.maxUploadBytesPerFrame)
                continue;

            if (totalVRAM + deltaBytes > s_Config.vramBudgetBytes)
                continue;

            if (c.tex->SetResidentMipOffset(c.desiredMip))
            {
                totalVRAM += deltaBytes;
                bytesThisFrame += deltaBytes;
                ++promotionsThisFrame;
                s_Tracked[c.key].estimatedBytes = c.tex->GetEstimatedGPUBytes();
                if (s_PendingPromotionCount > 0)
                    --s_PendingPromotionCount;
            }
        }

        // Reset per-frame distance/priority accumulators for next frame
        for (auto &[ptr, entry] : s_Tracked)
        {
            (void)ptr;
            entry.minDistance = 1e9f;
            entry.maxScreenCoverage = 0.0f;
            entry.priority = 0.0f;
        }

        Texture::ProcessAsyncUploads(s_Config.maxUploadsPerFrame, s_Config.maxUploadBytesPerFrame);
    }

    uint64_t TextureStreamer::GetTrackedVRAMBytes()
    {
        uint64_t total = 0;
        for (const auto &[ptr, entry] : s_Tracked)
        {
            (void)ptr;
            if (auto tex = entry.texture.lock())
            {
                total += tex->GetEstimatedGPUBytes();
            }
        }
        return total;
    }

    uint32_t TextureStreamer::GetResidentTextureCount()
    {
        uint32_t count = 0;
        for (const auto &[ptr, entry] : s_Tracked)
        {
            (void)ptr;
            if (auto tex = entry.texture.lock(); tex && (tex->IsReady() || tex->GetEstimatedGPUBytes() > 0))
            {
                ++count;
            }
        }
        return count;
    }

    uint32_t TextureStreamer::GetPendingPromotionCount()
    {
        return s_PendingPromotionCount;
    }

    uint64_t TextureStreamer::GetEvictionCount()
    {
        return s_EvictionCount;
    }
}
