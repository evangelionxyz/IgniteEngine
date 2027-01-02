// Copyright (c) 2026 Evangelion Manuhutu
#include "ignite_pch.hpp"
#include "texture_streamer.hpp"
#include "bindless_system.hpp"
#include "ignite/core/application.hpp"
#include "ignite/core/device/device_manager.hpp"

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
    uint32_t TextureStreamer::s_InFlightDiskReadCount = 0;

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
        s_InFlightDiskReadCount = 0;
        s_Config = TextureStreamerConfig{};
    }

    bool TextureStreamer::HasTrackedTextures()
    {
        return !s_Tracked.empty();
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
        // Reclaim completed GPU uploads and activate finished streamed promotions first
        // so resident byte totals and bindless descriptors are up-to-date before budgeting.
        Texture::PollCompletedAsyncUploads();

        ++s_FrameCounter;
        s_PendingPromotionCount = 0;
        s_InFlightDiskReadCount = 0;

        struct Candidate
        {
            Texture *key = nullptr;
            Ref<Texture> tex;
            float priority = 0.0f;
            float minDistance = 1e9f;
            uint64_t lastRequestedFrame = 0;
            uint64_t lastResChangeFrame = 0;
            uint32_t desiredMip = 0;
        };

        std::vector<Candidate> active;
        active.reserve(s_Tracked.size());
        std::vector<Ref<Texture>> readyToUpload;

        uint64_t totalVRAM = 0;
        uint64_t inFlightPendingBytes = 0;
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

            const TextureStreamingState st = tex->GetStreamingState();
            const uint64_t currentBytes = tex->GetEstimatedGPUBytes();
            if (st == TextureStreamingState::LoadingFromDisk || st == TextureStreamingState::Uploading)
            {
                if (st == TextureStreamingState::LoadingFromDisk)
                    ++s_InFlightDiskReadCount;
                const uint64_t targetBytes = tex->CalculateEstimatedGPUBytes(tex->GetInFlightTargetMip());
                if (targetBytes > currentBytes)
                    inFlightPendingBytes += (targetBytes - currentBytes);
            }
            else if (st == TextureStreamingState::ReadyToUpload)
            {
                readyToUpload.push_back(tex);
                const uint64_t targetBytes = tex->CalculateEstimatedGPUBytes(tex->GetInFlightTargetMip());
                if (targetBytes > currentBytes)
                    inFlightPendingBytes += (targetBytes - currentBytes);
            }

            it->second.estimatedBytes = currentBytes;
            totalVRAM += currentBytes;

            if (tex->GetResidentMipOffset() > it->second.desiredMipOffset)
            {
                ++s_PendingPromotionCount;
            }

            active.push_back({
                it->first, tex, it->second.priority, it->second.minDistance,
                it->second.lastRequestedFrame, it->second.lastResChangeFrame, it->second.desiredMipOffset
            });
            ++it;
        }

        // 0. Submit completed async DDS mip disk reads (activation happens after GPU fence completes)
        if (!readyToUpload.empty())
        {
            Texture::ProcessStreamedPromotions(readyToUpload);
            totalVRAM = 0;
            inFlightPendingBytes = 0;
            for (const Candidate &c : active)
            {
                auto it = s_Tracked.find(c.key);
                if (it == s_Tracked.end())
                    continue;
                const uint64_t nowBytes = c.tex->GetEstimatedGPUBytes();
                if (nowBytes != it->second.estimatedBytes)
                {
                    it->second.estimatedBytes = nowBytes;
                    it->second.lastResChangeFrame = s_FrameCounter;
                }
                totalVRAM += nowBytes;
                const TextureStreamingState st = c.tex->GetStreamingState();
                if (st == TextureStreamingState::LoadingFromDisk || st == TextureStreamingState::ReadyToUpload || st == TextureStreamingState::Uploading)
                {
                    const uint64_t targetBytes = c.tex->CalculateEstimatedGPUBytes(c.tex->GetInFlightTargetMip());
                    if (targetBytes > nowBytes)
                        inFlightPendingBytes += (targetBytes - nowBytes);
                }
            }
        }

        uint64_t projectedVRAM = totalVRAM + inFlightPendingBytes;
        bool anyBindlessUpdate = false;

        // 1. Stale eviction: demote unseen textures back to tail mip even when under budget
        if (s_Config.demoteAfterUnseenFrames > 0)
        {
            for (const Candidate &c : active)
            {
                if (!c.tex->IsReady() || !c.tex->IsStreamingEnabled())
                    continue;
                if (c.tex->GetStreamingState() != TextureStreamingState::Idle)
                    continue;
                const uint32_t tailMip = c.tex->GetTailMipOffset();
                if (c.tex->GetResidentMipOffset() >= tailMip)
                    continue;
                if (s_FrameCounter <= c.lastRequestedFrame + s_Config.demoteAfterUnseenFrames)
                    continue;
                if (c.lastResChangeFrame > 0 && s_FrameCounter < c.lastResChangeFrame + s_Config.minFramesBetweenResChanges)
                    continue;

                const uint64_t beforeBytes = c.tex->GetEstimatedGPUBytes();
                const bool demoted = c.tex->HasStreamingBacking()
                    ? c.tex->DemoteToTail()
                    : c.tex->SetResidentMipOffset(tailMip);
                if (demoted)
                {
                    const uint64_t afterBytes = c.tex->GetEstimatedGPUBytes();
                    const uint64_t freed = beforeBytes - afterBytes;
                    totalVRAM = (totalVRAM >= freed) ? (totalVRAM - freed) : 0;
                    projectedVRAM = (projectedVRAM >= freed) ? (projectedVRAM - freed) : 0;
                    auto &entry = s_Tracked[c.key];
                    entry.estimatedBytes = afterBytes;
                    entry.lastResChangeFrame = s_FrameCounter;
                    ++s_EvictionCount;
                    anyBindlessUpdate = true;
                }
            }
        }

        // 2. Budget eviction: demote lowest-priority & farthest idle textures back to tail mip if over VRAM budget
        if (totalVRAM > s_Config.vramBudgetBytes && !active.empty())
        {
            std::vector<Candidate> evictOrder = active;
            std::sort(evictOrder.begin(), evictOrder.end(), [](const Candidate &a, const Candidate &b)
            {
                if (a.lastRequestedFrame != b.lastRequestedFrame)
                    return a.lastRequestedFrame < b.lastRequestedFrame; // LRU first
                return a.priority < b.priority; // lowest priority first
            });

            auto tryEvictPass = [&](bool respectHysteresis)
            {
                for (const Candidate &c : evictOrder)
                {
                    if (totalVRAM <= s_Config.vramBudgetBytes)
                        break;
                    if (!c.tex->IsReady())
                        continue;
                    if (c.tex->GetStreamingState() != TextureStreamingState::Idle)
                        continue;
                    if (respectHysteresis && c.lastResChangeFrame > 0 && s_FrameCounter < c.lastResChangeFrame + s_Config.minFramesBetweenResChanges)
                        continue;

                    const uint32_t tailMip = c.tex->GetTailMipOffset();
                    if (c.tex->GetResidentMipOffset() < tailMip)
                    {
                        const uint64_t beforeBytes = c.tex->GetEstimatedGPUBytes();
                        const bool demoted = c.tex->HasStreamingBacking()
                            ? c.tex->DemoteToTail()
                            : c.tex->SetResidentMipOffset(tailMip);
                        if (demoted)
                        {
                            const uint64_t afterBytes = c.tex->GetEstimatedGPUBytes();
                            const uint64_t freed = beforeBytes - afterBytes;
                            totalVRAM = (totalVRAM >= freed) ? (totalVRAM - freed) : 0;
                            projectedVRAM = (projectedVRAM >= freed) ? (projectedVRAM - freed) : 0;
                            auto &entry = s_Tracked[c.key];
                            entry.estimatedBytes = afterBytes;
                            entry.lastResChangeFrame = s_FrameCounter;
                            ++s_EvictionCount;
                            anyBindlessUpdate = true;
                        }
                    }
                }
            };

            tryEvictPass(true);
            if (totalVRAM > s_Config.vramBudgetBytes)
            {
                tryEvictPass(false);
            }
        }

        // 3. Promote highest-priority textures up to per-frame caps (accounting for in-flight bytes)
        std::sort(active.begin(), active.end(), [](const Candidate &a, const Candidate &b)
        {
            return a.priority > b.priority;
        });

        const bool hasGpuDevice = (DeviceManager::GetInstance() != nullptr && DeviceManager::GetInstance()->GetDevice() != nullptr);
        uint32_t promotionsThisFrame = 0;
        uint64_t bytesThisFrame = 0;
        for (const Candidate &c : active)
        {
            if (promotionsThisFrame >= s_Config.maxUploadsPerFrame)
                break;
            if (!c.tex->IsReady())
                continue;
            if (c.tex->GetStreamingState() != TextureStreamingState::Idle)
                continue;

            const uint32_t curMip = c.tex->GetResidentMipOffset();
            if (curMip <= c.desiredMip)
                continue;

            if (c.lastResChangeFrame > 0 && s_FrameCounter < c.lastResChangeFrame + s_Config.minFramesBetweenResChanges)
                continue;

            const uint64_t curBytes = c.tex->GetEstimatedGPUBytes();
            const uint64_t nextBytes = c.tex->CalculateEstimatedGPUBytes(c.desiredMip);
            const uint64_t deltaBytes = (nextBytes > curBytes) ? (nextBytes - curBytes) : 0;
            if (promotionsThisFrame > 0 && bytesThisFrame + deltaBytes > s_Config.maxUploadBytesPerFrame)
                continue;

            if (projectedVRAM + deltaBytes > s_Config.vramBudgetBytes)
                continue;

            if (c.tex->HasStreamingBacking() && hasGpuDevice && Application::IsRenderThreadRunning())
            {
                if (s_InFlightDiskReadCount >= s_Config.maxConcurrentDiskReads)
                    continue;
                if (c.tex->BeginAsyncMipPromotion(c.tex, c.desiredMip))
                {
                    ++s_InFlightDiskReadCount;
                    ++promotionsThisFrame;
                    bytesThisFrame += deltaBytes;
                    projectedVRAM += deltaBytes;
                }
            }
            else if (c.tex->SetResidentMipOffset(c.desiredMip))
            {
                totalVRAM += deltaBytes;
                projectedVRAM += deltaBytes;
                bytesThisFrame += deltaBytes;
                ++promotionsThisFrame;
                auto &entry = s_Tracked[c.key];
                entry.estimatedBytes = c.tex->GetEstimatedGPUBytes();
                entry.lastResChangeFrame = s_FrameCounter;
                anyBindlessUpdate = true;
                if (s_PendingPromotionCount > 0)
                    --s_PendingPromotionCount;
            }
        }

        if (anyBindlessUpdate && BindlessSystem::HasPendingWrites())
        {
            BindlessSystem::FlushPendingWrites();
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

    uint32_t TextureStreamer::GetInFlightDiskReadCount()
    {
        return s_InFlightDiskReadCount;
    }

    uint64_t TextureStreamer::GetEvictionCount()
    {
        return s_EvictionCount;
    }
}
