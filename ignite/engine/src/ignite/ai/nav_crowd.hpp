// Copyright (c) 2026 Evangelion Manuhutu
#pragma once
#ifndef IGN_AI_NAV_CROWD_HPP
#define IGN_AI_NAV_CROWD_HPP

#include "ignite/core/base.hpp"
#include "nav_mesh.hpp"

#include <glm/glm.hpp>
#include <cstdint>
#include <unordered_set>
#include <vector>

namespace ignite
{
    struct NavCrowdAgent
    {
        uint64_t id = 0;
        glm::vec3 position = glm::vec3(0.0f);
        glm::vec3 velocity = glm::vec3(0.0f);
        glm::vec3 desiredVelocity = glm::vec3(0.0f);
        glm::vec3 target = glm::vec3(0.0f);
        float radius = 0.4f;
        float maxSpeed = 4.0f;
        float acceleration = 12.0f;
        float stoppingDistance = 0.25f;
        float avoidanceWeight = 1.0f;
        bool hasTarget = false;
        bool active = true;
        bool updatePosition = true;

        std::vector<glm::vec3> path;
        size_t pathCursor = 0;
    };

    class IGN_API NavCrowd
    {
    public:
        NavCrowd() = default;
        ~NavCrowd() = default;

        void Clear();
        NavCrowdAgent *AddOrUpdateAgent(const NavCrowdAgent &agent);
        void RemoveAgent(uint64_t id);
        NavCrowdAgent *FindAgent(uint64_t id);

        bool SetAgentTarget(uint64_t id, const glm::vec3 &target, const NavMesh *navMesh);
        void ClearAgentTarget(uint64_t id);
        void SyncAgentPosition(uint64_t id, const glm::vec3 &pos, const NavMesh *navMesh);
        void PruneInactiveAgents(const std::unordered_set<uint64_t> &activeIds);
        void Update(float deltaTime, const NavMesh *navMesh);

        const std::vector<NavCrowdAgent> &GetAgents() const { return m_Agents; }

    private:
        std::vector<NavCrowdAgent> m_Agents;
    };
}

#endif
