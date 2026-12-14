// Copyright (c) 2026 Evangelion Manuhutu

#include "ignite_pch.hpp"
#include "nav_crowd.hpp"

#include <algorithm>
#include <cmath>

namespace ignite
{
    void NavCrowd::Clear()
    {
        m_Agents.clear();
    }

    NavCrowdAgent *NavCrowd::AddOrUpdateAgent(const NavCrowdAgent &agent)
    {
        if (NavCrowdAgent *existing = FindAgent(agent.id))
        {
            existing->radius = agent.radius;
            existing->maxSpeed = agent.maxSpeed;
            existing->acceleration = agent.acceleration;
            existing->stoppingDistance = agent.stoppingDistance;
            existing->avoidanceWeight = agent.avoidanceWeight;
            existing->active = agent.active;
            existing->updatePosition = agent.updatePosition;
            return existing;
        }
        m_Agents.push_back(agent);
        return &m_Agents.back();
    }

    void NavCrowd::RemoveAgent(uint64_t id)
    {
        std::erase_if(m_Agents, [id](const NavCrowdAgent &a) { return a.id == id; });
    }

    NavCrowdAgent *NavCrowd::FindAgent(uint64_t id)
    {
        for (auto &a : m_Agents)
        {
            if (a.id == id)
                return &a;
        }
        return nullptr;
    }

    bool NavCrowd::SetAgentTarget(uint64_t id, const glm::vec3 &target, const NavMesh *navMesh)
    {
        NavCrowdAgent *agent = FindAgent(id);
        if (!agent)
            return false;

        agent->target = target;
        agent->pathCursor = 0;
        agent->path.clear();

        if (navMesh && navMesh->IsBuilt())
        {
            if (navMesh->FindPath(agent->position, target, agent->path, true))
            {
                agent->hasTarget = true;
                return true;
            }
            agent->hasTarget = false;
            return false;
        }

        // Direct fallback if no navmesh is baked
        agent->path.push_back(target);
        agent->hasTarget = true;
        return true;
    }

    void NavCrowd::ClearAgentTarget(uint64_t id)
    {
        if (NavCrowdAgent *agent = FindAgent(id))
        {
            agent->hasTarget = false;
            agent->path.clear();
            agent->pathCursor = 0;
            agent->desiredVelocity = glm::vec3(0.0f);
        }
    }

    void NavCrowd::SyncAgentPosition(uint64_t id, const glm::vec3 &pos, const NavMesh *navMesh)
    {
        NavCrowdAgent *agent = FindAgent(id);
        if (!agent)
            return;

        agent->position = pos;
        if (navMesh && navMesh->IsBuilt())
        {
            float walkableY = 0.0f;
            if (navMesh->IsPointWalkable(agent->position, walkableY))
            {
                agent->position.y = walkableY;
            }
            else
            {
                glm::vec3 snapped;
                if (navMesh->SampleNearestPoint(agent->position, snapped, std::max(1.5f, agent->radius * 3.0f)))
                {
                    agent->position = snapped;
                }
            }
        }
    }

    void NavCrowd::PruneInactiveAgents(const std::unordered_set<uint64_t> &activeIds)
    {
        std::erase_if(m_Agents, [&activeIds](const NavCrowdAgent &a)
        {
            return activeIds.find(a.id) == activeIds.end();
        });
    }

    void NavCrowd::Update(float deltaTime, const NavMesh *navMesh)
    {
        const float dt = std::clamp(deltaTime, 0.0f, 0.1f);
        if (dt <= 0.0f)
            return;

        // Compute desired velocities toward current waypoint
        std::vector<glm::vec3> desiredVel(m_Agents.size(), glm::vec3(0.0f));
        for (size_t i = 0; i < m_Agents.size(); ++i)
        {
            NavCrowdAgent &a = m_Agents[i];
            if (!a.active || !a.hasTarget || a.path.empty())
                continue;

            while (a.pathCursor < a.path.size())
            {
                glm::vec3 toWp = a.path[a.pathCursor] - a.position;
                toWp.y = 0.0f;
                const float wpDist = glm::length(toWp);
                const bool isLast = (a.pathCursor + 1 == a.path.size());
                const float threshold = isLast ? a.stoppingDistance : std::max(a.radius, 0.35f);
                if (wpDist <= threshold)
                {
                    ++a.pathCursor;
                    if (isLast)
                    {
                        a.hasTarget = false;
                        break;
                    }
                }
                else
                {
                    float targetSpeed = a.maxSpeed;
                    if (isLast)
                    {
                        const float slowdownRadius = std::max(a.stoppingDistance * 2.5f, 1.0f);
                        if (wpDist < slowdownRadius)
                        {
                            targetSpeed *= std::clamp(wpDist / slowdownRadius, 0.25f, 1.0f);
                        }
                    }
                    desiredVel[i] = (toWp / wpDist) * targetSpeed;
                    break;
                }
            }
        }

        // RVO-style reciprocal collision avoidance
        const float timeHorizon = 1.5f;
        for (size_t i = 0; i < m_Agents.size(); ++i)
        {
            NavCrowdAgent &a = m_Agents[i];
            if (!a.active)
                continue;

            glm::vec3 steer = desiredVel[i];
            if (a.avoidanceWeight > 0.0f)
            {
                glm::vec3 avoidance(0.0f);
                for (size_t j = 0; j < m_Agents.size(); ++j)
                {
                    if (i == j || !m_Agents[j].active)
                        continue;

                    const NavCrowdAgent &b = m_Agents[j];
                    glm::vec3 relPos = b.position - a.position;
                    relPos.y = 0.0f;
                    const float dist = glm::length(relPos);
                    const float combinedRadius = a.radius + b.radius;
                    const float detectDist = combinedRadius + a.maxSpeed * timeHorizon * 0.5f;

                    if (dist < detectDist && dist > 1e-4f)
                    {
                        const glm::vec3 dir = relPos / dist;
                        // Repulsion + tangential RVO steer
                        const float overlap = std::max(0.0f, combinedRadius - dist);
                        const float proximity = 1.0f - std::clamp(dist / detectDist, 0.0f, 1.0f);
                        avoidance -= dir * (overlap * 6.0f + proximity * a.maxSpeed * 0.85f);

                        // Right-hand side preference to resolve head-on deadlocks
                        const glm::vec3 relVel = desiredVel[i] - desiredVel[j];
                        if (glm::dot(relVel, dir) > 0.0f)
                        {
                            const glm::vec3 right(-dir.z, 0.0f, dir.x);
                            avoidance += right * (proximity * a.maxSpeed * 0.45f);
                        }
                    }
                }
                steer += avoidance * a.avoidanceWeight;
            }

            const float speed = glm::length(steer);
            if (speed > a.maxSpeed && speed > 1e-5f)
            {
                steer = (steer / speed) * a.maxSpeed;
            }

            a.desiredVelocity = steer;

            // Smooth acceleration toward steering velocity
            const glm::vec3 dv = steer - a.velocity;
            const float maxDv = a.acceleration * dt;
            const float dvLen = glm::length(dv);
            if (dvLen > maxDv && dvLen > 1e-5f)
                a.velocity += (dv / dvLen) * maxDv;
            else
                a.velocity = steer;

            if (a.updatePosition)
            {
                const glm::vec3 candidatePos = a.position + a.velocity * dt;
                if (navMesh && navMesh->IsBuilt())
                {
                    float walkableY = 0.0f;
                    if (navMesh->IsPointWalkable(candidatePos, walkableY))
                    {
                        a.position = glm::vec3(candidatePos.x, walkableY, candidatePos.z);
                    }
                    else
                    {
                        glm::vec3 snapped;
                        if (navMesh->SampleNearestPoint(candidatePos, snapped, std::max(1.0f, a.radius * 3.0f)))
                        {
                            a.position = snapped;
                        }
                        else
                        {
                            a.position = candidatePos;
                        }
                    }
                }
                else
                {
                    a.position = candidatePos;
                }
            }
        }
    }
}
