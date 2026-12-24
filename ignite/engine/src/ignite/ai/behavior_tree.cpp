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

    void BTSelector::Reset()
    {
        m_LastRunningChild = std::numeric_limits<size_t>::max();
        BTCompositeNode::Reset();
    }

    BTStatus BTSelector::Tick(BTContext &ctx)
    {
        const size_t startIdx = m_Reactive ? 0 : m_RunningIndex;
        for (size_t i = startIdx; i < m_Children.size(); ++i)
        {
            const BTStatus status = m_Children[i]->Tick(ctx);
            if (status == BTStatus::Running)
            {
                if (m_Reactive && m_LastRunningChild != std::numeric_limits<size_t>::max() && m_LastRunningChild != i && m_LastRunningChild < m_Children.size())
                {
                    m_Children[m_LastRunningChild]->Reset();
                }
                m_RunningIndex = i;
                m_LastRunningChild = i;
                return BTStatus::Running;
            }
            if (status == BTStatus::Success)
            {
                if (m_Reactive && m_LastRunningChild != std::numeric_limits<size_t>::max() && m_LastRunningChild != i && m_LastRunningChild < m_Children.size())
                {
                    m_Children[m_LastRunningChild]->Reset();
                }
                m_RunningIndex = 0;
                m_LastRunningChild = std::numeric_limits<size_t>::max();
                return BTStatus::Success;
            }
        }
        if (m_Reactive && m_LastRunningChild != std::numeric_limits<size_t>::max() && m_LastRunningChild < m_Children.size())
        {
            m_Children[m_LastRunningChild]->Reset();
        }
        m_RunningIndex = 0;
        m_LastRunningChild = std::numeric_limits<size_t>::max();
        return BTStatus::Failure;
    }

    void BTReactiveSelector::Reset()
    {
        m_LastRunningChild = std::numeric_limits<size_t>::max();
        BTCompositeNode::Reset();
    }

    BTStatus BTReactiveSelector::Tick(BTContext &ctx)
    {
        for (size_t i = 0; i < m_Children.size(); ++i)
        {
            const BTStatus status = m_Children[i]->Tick(ctx);
            if (status == BTStatus::Running)
            {
                if (m_LastRunningChild != std::numeric_limits<size_t>::max() && m_LastRunningChild != i && m_LastRunningChild < m_Children.size())
                {
                    m_Children[m_LastRunningChild]->Reset();
                }
                m_RunningIndex = i;
                m_LastRunningChild = i;
                return BTStatus::Running;
            }
            if (status == BTStatus::Success)
            {
                if (m_LastRunningChild != std::numeric_limits<size_t>::max() && m_LastRunningChild != i && m_LastRunningChild < m_Children.size())
                {
                    m_Children[m_LastRunningChild]->Reset();
                }
                m_RunningIndex = 0;
                m_LastRunningChild = std::numeric_limits<size_t>::max();
                return BTStatus::Success;
            }
        }
        if (m_LastRunningChild != std::numeric_limits<size_t>::max() && m_LastRunningChild < m_Children.size())
        {
            m_Children[m_LastRunningChild]->Reset();
        }
        m_RunningIndex = 0;
        m_LastRunningChild = std::numeric_limits<size_t>::max();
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
        if (ctx.lastLeafName) *ctx.lastLeafName = name;
        m_Elapsed += std::max(0.0f, ctx.deltaTime);
        if (m_Elapsed >= m_Duration)
        {
            m_Elapsed = 0.0f;
            if (ctx.activeNodeName) *ctx.activeNodeName = name;
            return BTStatus::Success;
        }
        if (ctx.activeNodeName) *ctx.activeNodeName = name;
        return BTStatus::Running;
    }

    BTStatus BTCondition::Tick(BTContext &ctx)
    {
        if (ctx.lastLeafName) *ctx.lastLeafName = name;
        if (!m_Predicate)
            return BTStatus::Failure;
        const BTStatus s = m_Predicate(ctx) ? BTStatus::Success : BTStatus::Failure;
        if (s == BTStatus::Success && ctx.activeNodeName && ctx.activeNodeName->empty())
            *ctx.activeNodeName = name;
        return s;
    }

    BTStatus BTAction::Tick(BTContext &ctx)
    {
        if (ctx.lastLeafName) *ctx.lastLeafName = name;
        if (!m_Action)
            return BTStatus::Failure;
        const BTStatus s = m_Action(ctx);
        if (ctx.activeNodeName && (s == BTStatus::Running || s == BTStatus::Success))
            *ctx.activeNodeName = name;
        return s;
    }

    BTStatus BehaviorTreeRunner::Tick(float deltaTime, uint64_t entityUUID)
    {
        if (!m_Root)
            return BTStatus::Failure;

        m_ActiveNodeName.clear();
        BTContext ctx;
        ctx.deltaTime = deltaTime;
        ctx.entityUUID = entityUUID;
        ctx.blackboard = &m_Blackboard;
        ctx.activeNodeName = &m_ActiveNodeName;
        ctx.lastLeafName = &m_LastLeafName;
        m_LastStatus = m_Root->Tick(ctx);
        if (m_ActiveNodeName.empty())
            m_ActiveNodeName = m_LastLeafName;
        return m_LastStatus;
    }

    void BehaviorTreeRunner::Reset()
    {
        m_ActiveNodeName.clear();
        m_LastLeafName.clear();
        m_LastStatus = BTStatus::Failure;
        if (m_Root)
            m_Root->Reset();
    }
}
