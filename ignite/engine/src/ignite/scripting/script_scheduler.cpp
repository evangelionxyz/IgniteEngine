// Copyright (c) 2026 Evangelion Manuhutu

#include "ignite_pch.hpp"
#include "script_scheduler.hpp"

#include <algorithm>

namespace ignite
{
    ScriptScheduler::ScriptScheduler() = default;
    ScriptScheduler::~ScriptScheduler() = default;

    ScheduledTaskId ScriptScheduler::ScheduleAfter(float delaySeconds, std::function<void()> callback, uint64_t ownerEntityUUID)
    {
        if (!callback)
            return kInvalidScheduledTaskId;

        std::lock_guard<std::mutex> lock(m_Mutex);
        TaskEntry entry;
        entry.id = m_NextId++;
        entry.ownerEntityUUID = ownerEntityUUID;
        entry.kind = TaskKind::OneShot;
        entry.remaining = std::max(0.0f, delaySeconds);
        entry.callback = std::move(callback);

        const ScheduledTaskId id = entry.id;
        if (m_Updating)
            m_PendingAdd.push_back(std::move(entry));
        else
            m_Tasks.push_back(std::move(entry));
        return id;
    }

    ScheduledTaskId ScriptScheduler::ScheduleEvery(float intervalSeconds, std::function<void()> callback, uint32_t maxRepeats, uint64_t ownerEntityUUID)
    {
        if (!callback)
            return kInvalidScheduledTaskId;

        std::lock_guard<std::mutex> lock(m_Mutex);
        TaskEntry entry;
        entry.id = m_NextId++;
        entry.ownerEntityUUID = ownerEntityUUID;
        entry.kind = TaskKind::Repeating;
        entry.interval = std::max(0.0001f, intervalSeconds);
        entry.remaining = entry.interval;
        entry.remainingRepeats = maxRepeats;
        entry.callback = std::move(callback);

        const ScheduledTaskId id = entry.id;
        if (m_Updating)
            m_PendingAdd.push_back(std::move(entry));
        else
            m_Tasks.push_back(std::move(entry));
        return id;
    }

    ScheduledTaskId ScriptScheduler::ScheduleNextFrame(std::function<void()> callback, uint64_t ownerEntityUUID)
    {
        if (!callback)
            return kInvalidScheduledTaskId;

        std::lock_guard<std::mutex> lock(m_Mutex);
        TaskEntry entry;
        entry.id = m_NextId++;
        entry.ownerEntityUUID = ownerEntityUUID;
        entry.kind = TaskKind::NextFrame;
        entry.remaining = 0.0f;
        entry.callback = std::move(callback);

        const ScheduledTaskId id = entry.id;
        if (m_Updating)
            m_PendingAdd.push_back(std::move(entry));
        else
            m_Tasks.push_back(std::move(entry));
        return id;
    }

    ScheduledTaskId ScriptScheduler::ScheduleCoroutine(std::function<float(float)> stepFn, uint64_t ownerEntityUUID)
    {
        if (!stepFn)
            return kInvalidScheduledTaskId;

        std::lock_guard<std::mutex> lock(m_Mutex);
        TaskEntry entry;
        entry.id = m_NextId++;
        entry.ownerEntityUUID = ownerEntityUUID;
        entry.kind = TaskKind::Coroutine;
        entry.remaining = 0.0f;
        entry.coroutineStep = std::move(stepFn);

        const ScheduledTaskId id = entry.id;
        if (m_Updating)
            m_PendingAdd.push_back(std::move(entry));
        else
            m_Tasks.push_back(std::move(entry));
        return id;
    }

    bool ScriptScheduler::Cancel(ScheduledTaskId id)
    {
        if (id == kInvalidScheduledTaskId)
            return false;

        std::lock_guard<std::mutex> lock(m_Mutex);
        for (auto &t : m_Tasks)
        {
            if (t.id == id && !t.cancelled)
            {
                t.cancelled = true;
                return true;
            }
        }
        for (auto &t : m_PendingAdd)
        {
            if (t.id == id && !t.cancelled)
            {
                t.cancelled = true;
                return true;
            }
        }
        return false;
    }

    bool ScriptScheduler::Pause(ScheduledTaskId id)
    {
        std::lock_guard<std::mutex> lock(m_Mutex);
        for (auto &t : m_Tasks)
            if (t.id == id && !t.cancelled) { t.paused = true; return true; }
        for (auto &t : m_PendingAdd)
            if (t.id == id && !t.cancelled) { t.paused = true; return true; }
        return false;
    }

    bool ScriptScheduler::Resume(ScheduledTaskId id)
    {
        std::lock_guard<std::mutex> lock(m_Mutex);
        for (auto &t : m_Tasks)
            if (t.id == id && !t.cancelled) { t.paused = false; return true; }
        for (auto &t : m_PendingAdd)
            if (t.id == id && !t.cancelled) { t.paused = false; return true; }
        return false;
    }

    void ScriptScheduler::CancelAllForEntity(uint64_t ownerEntityUUID)
    {
        if (ownerEntityUUID == 0)
            return;

        std::lock_guard<std::mutex> lock(m_Mutex);
        for (auto &t : m_Tasks)
            if (t.ownerEntityUUID == ownerEntityUUID)
                t.cancelled = true;
        for (auto &t : m_PendingAdd)
            if (t.ownerEntityUUID == ownerEntityUUID)
                t.cancelled = true;
    }

    void ScriptScheduler::Clear()
    {
        std::lock_guard<std::mutex> lock(m_Mutex);
        if (m_Updating)
        {
            for (auto &t : m_Tasks)
                t.cancelled = true;
            m_PendingAdd.clear();
        }
        else
        {
            m_Tasks.clear();
            m_PendingAdd.clear();
        }
    }

    void ScriptScheduler::Update(float deltaTime)
    {
        const float dt = std::max(0.0f, deltaTime);

        {
            std::lock_guard<std::mutex> lock(m_Mutex);
            m_Updating = true;
        }

        // Snapshot iteration count so tasks added during this tick run on next tick
        size_t count = 0;
        {
            std::lock_guard<std::mutex> lock(m_Mutex);
            count = m_Tasks.size();
        }

        for (size_t i = 0; i < count; ++i)
        {
            std::function<void()> cb;
            std::function<float(float)> coro;
            TaskKind kind = TaskKind::OneShot;
            bool shouldRun = false;

            {
                std::lock_guard<std::mutex> lock(m_Mutex);
                TaskEntry &t = m_Tasks[i];
                if (t.cancelled || t.paused)
                    continue;

                if (t.kind == TaskKind::NextFrame)
                {
                    shouldRun = true;
                    cb = t.callback;
                    t.cancelled = true;
                }
                else
                {
                    t.remaining -= dt;
                    if (t.remaining <= 0.0f)
                    {
                        shouldRun = true;
                        kind = t.kind;
                        if (t.kind == TaskKind::Coroutine)
                        {
                            coro = t.coroutineStep;
                        }
                        else
                        {
                            cb = t.callback;
                            if (t.kind == TaskKind::OneShot)
                            {
                                t.cancelled = true;
                            }
                            else if (t.kind == TaskKind::Repeating)
                            {
                                if (t.remainingRepeats > 0)
                                {
                                    --t.remainingRepeats;
                                    if (t.remainingRepeats == 0)
                                        t.cancelled = true;
                                }
                                if (!t.cancelled)
                                    t.remaining += t.interval;
                            }
                        }
                    }
                }
            }

            if (shouldRun)
            {
                if (kind == TaskKind::Coroutine && coro)
                {
                    const float nextDelay = coro(dt);
                    std::lock_guard<std::mutex> lock(m_Mutex);
                    if (nextDelay < 0.0f)
                        m_Tasks[i].cancelled = true;
                    else
                        m_Tasks[i].remaining = nextDelay;
                }
                else if (cb)
                {
                    cb();
                }
            }
        }

        {
            std::lock_guard<std::mutex> lock(m_Mutex);
            m_Updating = false;
            std::erase_if(m_Tasks, [](const TaskEntry &t) { return t.cancelled; });
            if (!m_PendingAdd.empty())
            {
                for (auto &entry : m_PendingAdd)
                {
                    if (!entry.cancelled)
                        m_Tasks.push_back(std::move(entry));
                }
                m_PendingAdd.clear();
            }
        }
    }

    size_t ScriptScheduler::GetActiveTaskCount() const
    {
        std::lock_guard<std::mutex> lock(m_Mutex);
        size_t n = 0;
        for (const auto &t : m_Tasks)
            if (!t.cancelled) ++n;
        for (const auto &t : m_PendingAdd)
            if (!t.cancelled) ++n;
        return n;
    }

    bool ScriptScheduler::IsTaskActive(ScheduledTaskId id) const
    {
        std::lock_guard<std::mutex> lock(m_Mutex);
        for (const auto &t : m_Tasks)
            if (t.id == id && !t.cancelled) return true;
        for (const auto &t : m_PendingAdd)
            if (t.id == id && !t.cancelled) return true;
        return false;
    }
}
