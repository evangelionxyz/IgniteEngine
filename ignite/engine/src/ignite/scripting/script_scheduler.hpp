// Copyright (c) 2026 Evangelion Manuhutu
#pragma once
#ifndef IGN_SCRIPT_SCHEDULER_HPP
#define IGN_SCRIPT_SCHEDULER_HPP

#include "ignite/core/base.hpp"

#include <cstdint>
#include <functional>
#include <mutex>
#include <vector>

namespace ignite
{
    using ScheduledTaskId = uint64_t;
    static constexpr ScheduledTaskId kInvalidScheduledTaskId = 0;

    class IGN_API ScriptScheduler
    {
    public:
        ScriptScheduler();
        ~ScriptScheduler();

        // One-shot delayed callback (fires after delaySeconds)
        ScheduledTaskId ScheduleAfter(float delaySeconds, std::function<void()> callback, uint64_t ownerEntityUUID = 0);

        // Repeating interval callback (maxRepeats == 0 means infinite until cancelled)
        ScheduledTaskId ScheduleEvery(float intervalSeconds, std::function<void()> callback, uint32_t maxRepeats = 0, uint64_t ownerEntityUUID = 0);

        // Next-frame deferred callback
        ScheduledTaskId ScheduleNextFrame(std::function<void()> callback, uint64_t ownerEntityUUID = 0);

        // Yieldable step coroutine:
        //   stepFn(dt) returns:
        //     >= 0.0f -> wait that many seconds (0.0f = next frame) before resuming
        //     <  0.0f -> coroutine finished, remove task
        ScheduledTaskId ScheduleCoroutine(std::function<float(float)> stepFn, uint64_t ownerEntityUUID = 0);

        bool Cancel(ScheduledTaskId id);
        bool Pause(ScheduledTaskId id);
        bool Resume(ScheduledTaskId id);
        void CancelAllForEntity(uint64_t ownerEntityUUID);
        void Clear();

        // Advance all active timers & coroutines (safe for tasks to schedule/cancel during callback)
        void Update(float deltaTime);

        size_t GetActiveTaskCount() const;
        bool IsTaskActive(ScheduledTaskId id) const;

    private:
        enum class TaskKind : uint8_t
        {
            OneShot = 0,
            Repeating,
            NextFrame,
            Coroutine
        };

        struct TaskEntry
        {
            ScheduledTaskId id = 0;
            uint64_t ownerEntityUUID = 0;
            TaskKind kind = TaskKind::OneShot;
            float remaining = 0.0f;
            float interval = 0.0f;
            uint32_t remainingRepeats = 0; // 0 = infinite for Repeating
            bool paused = false;
            bool cancelled = false;
            std::function<void()> callback;
            std::function<float(float)> coroutineStep;
        };

        mutable std::mutex m_Mutex;
        std::vector<TaskEntry> m_Tasks;
        std::vector<TaskEntry> m_PendingAdd;
        ScheduledTaskId m_NextId = 1;
        bool m_Updating = false;
    };
}

#endif
