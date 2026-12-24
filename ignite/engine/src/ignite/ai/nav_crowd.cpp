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
            existing->facingMode = agent.facingMode;
            existing->faceTargetPos = agent.faceTargetPos;
            existing->angularSpeedDeg = agent.angularSpeedDeg;
            existing->stuckCheckWindow = agent.stuckCheckWindow;
            existing->stuckMinProgress = agent.stuckMinProgress;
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
        agent->stuckTimer = 0.0f;
        agent->stuckAnchorPos = agent->position;
        agent->stuckInitialized = true;
        agent->wasStuck = false;
        agent->lastNavRevision = (navMesh && navMesh->IsBuilt()) ? navMesh->GetTopologyRevision() : 0;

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
            const float maxStep = navMesh->GetSettings().maxStepHeight + 0.15f;
            float walkableY = 0.0f;
            if (navMesh->IsPointWalkable(agent->position, walkableY) && std::abs(walkableY - agent->position.y) <= maxStep)
            {
                agent->position.y = walkableY;
            }
            else
            {
                glm::vec3 snapped;
                if (navMesh->SampleNearestPoint(agent->position, snapped, std::max(1.5f, agent->radius * 3.0f))
                    && std::abs(snapped.y - agent->position.y) <= maxStep * 2.0f)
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

        // Automatic repath when dynamic obstacles modify the NavMesh topology
        if (navMesh && navMesh->IsBuilt())
        {
            const uint64_t navRev = navMesh->GetTopologyRevision();
            for (auto &a : m_Agents)
            {
                if (a.active && a.hasTarget && a.lastNavRevision != navRev)
                {
                    ++a.repathCount;
                    SetAgentTarget(a.id, a.target, navMesh);
                }
            }
        }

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
                    const float maxStep = navMesh->GetSettings().maxStepHeight + 0.15f;
                    float walkableY = 0.0f;
                    if (navMesh->IsPointWalkable(candidatePos, walkableY) && std::abs(walkableY - a.position.y) <= maxStep)
                    {
                        a.position = glm::vec3(candidatePos.x, walkableY, candidatePos.z);
                    }
                    else
                    {
                        const glm::vec3 slideX(candidatePos.x, a.position.y, a.position.z);
                        const glm::vec3 slideZ(a.position.x, a.position.y, candidatePos.z);
                        if (navMesh->IsPointWalkable(slideX, walkableY) && std::abs(walkableY - a.position.y) <= maxStep)
                        {
                            a.position = glm::vec3(slideX.x, walkableY, slideX.z);
                        }
                        else if (navMesh->IsPointWalkable(slideZ, walkableY) && std::abs(walkableY - a.position.y) <= maxStep)
                        {
                            a.position = glm::vec3(slideZ.x, walkableY, slideZ.z);
                        }
                        else
                        {
                            glm::vec3 snapped;
                            if (navMesh->SampleNearestPoint(a.position, snapped, std::max(1.0f, a.radius * 3.0f))
                                && std::abs(snapped.y - a.position.y) <= maxStep * 2.0f)
                            {
                                a.position = snapped;
                            }
                        }
                    }
                }
                else
                {
                    a.position = candidatePos;
                }
            }

            // Stuck detection & automatic repathing
            if (a.hasTarget && !a.path.empty() && a.stuckCheckWindow > 0.05f)
            {
                if (!a.stuckInitialized)
                {
                    a.stuckAnchorPos = a.position;
                    a.stuckInitialized = true;
                    a.stuckTimer = 0.0f;
                }

                const float movedSq = (a.position.x - a.stuckAnchorPos.x) * (a.position.x - a.stuckAnchorPos.x)
                    + (a.position.z - a.stuckAnchorPos.z) * (a.position.z - a.stuckAnchorPos.z);
                if (movedSq >= a.stuckMinProgress * a.stuckMinProgress)
                {
                    a.stuckAnchorPos = a.position;
                    a.stuckTimer = 0.0f;
                    a.wasStuck = false;
                }
                else
                {
                    a.stuckTimer += dt;
                    if (a.stuckTimer >= a.stuckCheckWindow)
                    {
                        a.wasStuck = true;
                        ++a.repathCount;
                        a.stuckTimer = 0.0f;
                        a.stuckAnchorPos = a.position;
                        const uint64_t agentId = a.id;
                        const glm::vec3 savedTarget = a.target;
                        if (navMesh && navMesh->IsBuilt())
                        {
                            a.path.clear();
                            a.pathCursor = 0;
                            a.lastNavRevision = navMesh->GetTopologyRevision();
                            if (!navMesh->FindPath(a.position, savedTarget, a.path, true))
                                a.hasTarget = false;
                        }
                        else
                        {
                            a.path = { savedTarget };
                            a.pathCursor = 0;
                        }
                        (void)agentId;
                    }
                }
            }
            else
            {
                a.stuckTimer = 0.0f;
                a.stuckInitialized = false;
                a.wasStuck = false;
            }

            // Facing yaw update (FaceVelocity vs FaceTarget)
            glm::vec3 faceDir(0.0f);
            if (a.facingMode == NavFacingMode::FaceTarget)
            {
                faceDir = glm::vec3(a.faceTargetPos.x - a.position.x, 0.0f, a.faceTargetPos.z - a.position.z);
            }
            else
            {
                faceDir = glm::vec3(a.desiredVelocity.x, 0.0f, a.desiredVelocity.z);
                if (glm::dot(faceDir, faceDir) < 1e-4f)
                    faceDir = glm::vec3(a.velocity.x, 0.0f, a.velocity.z);
            }

            if (glm::dot(faceDir, faceDir) > 0.0025f)
            {
                constexpr float kPi = 3.14159265359f;
                constexpr float kTwoPi = 6.28318530718f;
                const float targetYaw = std::atan2(faceDir.x, faceDir.z);
                float diff = targetYaw - a.currentYaw;
                while (diff > kPi) diff -= kTwoPi;
                while (diff < -kPi) diff += kTwoPi;
                const float maxStep = glm::radians(std::max(10.0f, a.angularSpeedDeg)) * dt;
                a.currentYaw += std::clamp(diff, -maxStep, maxStep);
            }
        }
    }
}
