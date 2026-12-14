// Copyright (c) 2026 Evangelion Manuhutu

#include "ignite_pch.hpp"
#include "behavior_tree.hpp"

#include <algorithm>

namespace ignite
{
    void BTCompositeNode::Reset()
    {
        m_RunningIndex = 0;
        for (auto &c : m_Children)
            if (c) c->Reset();
    }

    BTStatus BTSelector::Tick(BTContext &ctx)
    {
        for (size_t i = m_RunningIndex; i < m_Children.size(); ++i)
        {
            const BTStatus status = m_Children[i]->Tick(ctx);
            if (status == BTStatus::Running)
            {
                m_RunningIndex = i;
                return BTStatus::Running;
            }
            if (status == BTStatus::Success)
            {
                m_RunningIndex = 0;
                return BTStatus::Success;
            }
        }
        m_RunningIndex = 0;
        return BTStatus::Failure;
    }

    BTStatus BTSequence::Tick(BTContext &ctx)
    {
        for (size_t i = m_RunningIndex; i < m_Children.size(); ++i)
        {
            const BTStatus status = m_Children[i]->Tick(ctx);
            if (status == BTStatus::Running)
            {
                m_RunningIndex = i;
                return BTStatus::Running;
            }
            if (status == BTStatus::Failure)
            {
                m_RunningIndex = 0;
                return BTStatus::Failure;
            }
        }
        m_RunningIndex = 0;
        return BTStatus::Success;
    }

    BTStatus BTParallel::Tick(BTContext &ctx)
    {
        size_t successes = 0;
        size_t failures = 0;
        for (auto &child : m_Children)
        {
            const BTStatus s = child->Tick(ctx);
            if (s == BTStatus::Success) ++successes;
            else if (s == BTStatus::Failure) ++failures;
        }
        if (successes >= m_SuccessThreshold)
            return BTStatus::Success;
        if (m_Children.size() - failures < m_SuccessThreshold)
            return BTStatus::Failure;
        return BTStatus::Running;
    }

    BTStatus BTInverter::Tick(BTContext &ctx)
    {
        if (!m_Child)
            return BTStatus::Failure;
        const BTStatus s = m_Child->Tick(ctx);
        if (s == BTStatus::Success) return BTStatus::Failure;
        if (s == BTStatus::Failure) return BTStatus::Success;
        return BTStatus::Running;
    }

    BTStatus BTRepeater::Tick(BTContext &ctx)
    {
        if (!m_Child)
            return BTStatus::Failure;
        const BTStatus s = m_Child->Tick(ctx);
        if (s == BTStatus::Running)
            return BTStatus::Running;

        ++m_Count;
        if (m_MaxCount > 0 && m_Count >= m_MaxCount)
        {
            m_Count = 0;
            return BTStatus::Success;
        }
        m_Child->Reset();
        return BTStatus::Running;
    }

    BTStatus BTCooldown::Tick(BTContext &ctx)
    {
        if (m_Timer > 0.0f)
        {
            m_Timer = std::max(0.0f, m_Timer - std::max(0.0f, ctx.deltaTime));
            return BTStatus::Failure;
        }
        if (!m_Child)
            return BTStatus::Failure;
        const BTStatus s = m_Child->Tick(ctx);
        if (s == BTStatus::Success)
        {
            m_Timer = m_Cooldown;
        }
        return s;
    }

    BTStatus BTWait::Tick(BTContext &ctx)
    {
        m_Elapsed += std::max(0.0f, ctx.deltaTime);
        if (m_Elapsed >= m_Duration)
        {
            m_Elapsed = 0.0f;
            return BTStatus::Success;
        }
        return BTStatus::Running;
    }

    BTStatus BTCondition::Tick(BTContext &ctx)
    {
        if (!m_Predicate)
            return BTStatus::Failure;
        return m_Predicate(ctx) ? BTStatus::Success : BTStatus::Failure;
    }

    BTStatus BTAction::Tick(BTContext &ctx)
    {
        if (!m_Action)
            return BTStatus::Failure;
        return m_Action(ctx);
    }

    BTStatus BehaviorTreeRunner::Tick(float deltaTime, uint64_t entityUUID)
    {
        if (!m_Root)
            return BTStatus::Failure;

        BTContext ctx;
        ctx.deltaTime = deltaTime;
        ctx.entityUUID = entityUUID;
        ctx.blackboard = &m_Blackboard;
        m_LastStatus = m_Root->Tick(ctx);
        return m_LastStatus;
    }

    void BehaviorTreeRunner::Reset()
    {
        if (m_Root)
            m_Root->Reset();
    }
}
