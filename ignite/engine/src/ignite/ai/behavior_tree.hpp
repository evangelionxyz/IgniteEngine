// Copyright (c) 2026 Evangelion Manuhutu
#pragma once
#ifndef IGN_AI_BEHAVIOR_TREE_HPP
#define IGN_AI_BEHAVIOR_TREE_HPP

#include "ignite/core/base.hpp"
#include "ignite/core/types.hpp"

#include <glm/glm.hpp>
#include <cstdint>
#include <functional>
#include <limits>
#include <string>
#include <unordered_map>
#include <variant>
#include <vector>

namespace ignite
{
    enum class BTStatus : uint8_t
    {
        Success = 0,
        Failure,
        Running
    };

    using BlackboardValue = std::variant<bool, int32_t, float, glm::vec3, std::string, uint64_t>;

    class IGN_API Blackboard
    {
    public:
        template<typename T>
        void Set(const std::string &key, const T &value)
        {
            m_Values[key] = value;
        }

        template<typename T>
        T Get(const std::string &key, const T &defaultValue = T{}) const
        {
            auto it = m_Values.find(key);
            if (it == m_Values.end())
                return defaultValue;
            if (const auto *val = std::get_if<T>(&it->second))
                return *val;
            return defaultValue;
        }

        bool Has(const std::string &key) const { return m_Values.contains(key); }
        void Remove(const std::string &key) { m_Values.erase(key); }
        void Clear() { m_Values.clear(); }

        const std::unordered_map<std::string, BlackboardValue> &GetAll() const { return m_Values; }

    private:
        std::unordered_map<std::string, BlackboardValue> m_Values;
    };

    struct BTContext
    {
        float deltaTime = 0.0f;
        uint64_t entityUUID = 0;
        Blackboard *blackboard = nullptr;
        std::string *activeNodeName = nullptr;
        std::string *lastLeafName = nullptr;
    };

    class IGN_API BTNode
    {
    public:
        explicit BTNode(std::string nodeName = "Node") : name(std::move(nodeName)) {}
        virtual ~BTNode() = default;

        virtual BTStatus Tick(BTContext &ctx) = 0;
        virtual void Reset() {}

        std::string name;
    };

    class IGN_API BTCompositeNode : public BTNode
    {
    public:
        using BTNode::BTNode;
        void AddChild(Ref<BTNode> child) { if (child) m_Children.push_back(std::move(child)); }
        void Reset() override;

    protected:
        std::vector<Ref<BTNode>> m_Children;
        size_t m_RunningIndex = 0;
    };

    // Succeeds as soon as any child succeeds. When reactive=true, re-evaluates higher-priority
    // children from index 0 each tick and resets any previously running lower-priority child on interrupt.
    class IGN_API BTSelector final : public BTCompositeNode
    {
    public:
        explicit BTSelector(std::string nodeName = "Selector", bool reactive = false)
            : BTCompositeNode(std::move(nodeName)), m_Reactive(reactive) {}
        void SetReactive(bool reactive) { m_Reactive = reactive; }
        bool IsReactive() const { return m_Reactive; }
        void Reset() override;
        BTStatus Tick(BTContext &ctx) override;

    private:
        bool m_Reactive = false;
        size_t m_LastRunningChild = std::numeric_limits<size_t>::max();
    };

    // Always evaluates children from index 0; higher-priority Running/Success immediately resets interrupted child.
    class IGN_API BTReactiveSelector final : public BTCompositeNode
    {
    public:
        using BTCompositeNode::BTCompositeNode;
        void Reset() override;
        BTStatus Tick(BTContext &ctx) override;

    private:
        size_t m_LastRunningChild = std::numeric_limits<size_t>::max();
    };

    // Runs children in order until one fails
    class IGN_API BTSequence final : public BTCompositeNode
    {
    public:
        using BTCompositeNode::BTCompositeNode;
        BTStatus Tick(BTContext &ctx) override;
    };

    // Runs all children concurrently; succeeds when successThreshold children succeed
    class IGN_API BTParallel final : public BTCompositeNode
    {
    public:
        explicit BTParallel(std::string nodeName = "Parallel", size_t successThreshold = 1)
            : BTCompositeNode(std::move(nodeName)), m_SuccessThreshold(successThreshold) {}
        BTStatus Tick(BTContext &ctx) override;

    private:
        size_t m_SuccessThreshold = 1;
    };

    // Decorators
    class IGN_API BTInverter final : public BTNode
    {
    public:
        explicit BTInverter(Ref<BTNode> child, std::string nodeName = "Inverter")
            : BTNode(std::move(nodeName)), m_Child(std::move(child)) {}
        BTStatus Tick(BTContext &ctx) override;
        void Reset() override { if (m_Child) m_Child->Reset(); }

    private:
        Ref<BTNode> m_Child;
    };

    class IGN_API BTRepeater final : public BTNode
    {
    public:
        BTRepeater(Ref<BTNode> child, uint32_t maxCount = 0, std::string nodeName = "Repeater")
            : BTNode(std::move(nodeName)), m_Child(std::move(child)), m_MaxCount(maxCount) {}
        BTStatus Tick(BTContext &ctx) override;
        void Reset() override { m_Count = 0; if (m_Child) m_Child->Reset(); }

    private:
        Ref<BTNode> m_Child;
        uint32_t m_MaxCount = 0; // 0 = infinite
        uint32_t m_Count = 0;
    };

    class IGN_API BTCooldown final : public BTNode
    {
    public:
        BTCooldown(Ref<BTNode> child, float cooldownSeconds, std::string nodeName = "Cooldown")
            : BTNode(std::move(nodeName)), m_Child(std::move(child)), m_Cooldown(cooldownSeconds) {}
        BTStatus Tick(BTContext &ctx) override;
        void Reset() override { m_Timer = 0.0f; if (m_Child) m_Child->Reset(); }

    private:
        Ref<BTNode> m_Child;
        float m_Cooldown = 1.0f;
        float m_Timer = 0.0f;
    };

    // Leaf nodes
    class IGN_API BTWait final : public BTNode
    {
    public:
        explicit BTWait(float durationSeconds, std::string nodeName = "Wait")
            : BTNode(std::move(nodeName)), m_Duration(durationSeconds) {}
        BTStatus Tick(BTContext &ctx) override;
        void Reset() override { m_Elapsed = 0.0f; }

    private:
        float m_Duration = 1.0f;
        float m_Elapsed = 0.0f;
    };

    class IGN_API BTCondition final : public BTNode
    {
    public:
        BTCondition(std::function<bool(BTContext &)> predicate, std::string nodeName = "Condition")
            : BTNode(std::move(nodeName)), m_Predicate(std::move(predicate)) {}
        BTStatus Tick(BTContext &ctx) override;

    private:
        std::function<bool(BTContext &)> m_Predicate;
    };

    class IGN_API BTAction final : public BTNode
    {
    public:
        BTAction(std::function<BTStatus(BTContext &)> actionFn, std::string nodeName = "Action")
            : BTNode(std::move(nodeName)), m_Action(std::move(actionFn)) {}
        BTStatus Tick(BTContext &ctx) override;

    private:
        std::function<BTStatus(BTContext &)> m_Action;
    };

    class IGN_API BehaviorTreeRunner
    {
    public:
        void SetRoot(Ref<BTNode> root) { m_Root = std::move(root); }
        Ref<BTNode> GetRoot() const { return m_Root; }

        BTStatus Tick(float deltaTime, uint64_t entityUUID = 0);
        void Reset();

        Blackboard &GetBlackboard() { return m_Blackboard; }
        const Blackboard &GetBlackboard() const { return m_Blackboard; }
        BTStatus GetLastStatus() const { return m_LastStatus; }
        const std::string &GetActiveNodeName() const { return m_ActiveNodeName; }
        const std::string &GetLastLeafName() const { return m_LastLeafName; }

    private:
        Ref<BTNode> m_Root;
        Blackboard m_Blackboard;
        BTStatus m_LastStatus = BTStatus::Failure;
        std::string m_ActiveNodeName;
        std::string m_LastLeafName;
    };
}

#endif
