// Copyright (c) 2026 Evangelion Manuhutu

#include "ignite_pch.hpp"
#include "nav_mesh.hpp"
#include "ignite/graphics/renderer/debug/debug_renderer.hpp"
#include "ignite/terrain/terrain.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <queue>

namespace ignite
{
    void NavMesh::Clear()
    {
        m_Nodes.clear();
        m_CellToNode.clear();
        m_GridW = 0;
        m_GridH = 0;
    }

    static bool PointInTriangle2D(const glm::vec2 &p, const glm::vec2 &a, const glm::vec2 &b, const glm::vec2 &c, float &u, float &v, float &w)
    {
        const glm::vec2 v0 = b - a;
        const glm::vec2 v1 = c - a;
        const glm::vec2 v2 = p - a;
        const float d00 = glm::dot(v0, v0);
        const float d01 = glm::dot(v0, v1);
        const float d11 = glm::dot(v1, v1);
        const float d20 = glm::dot(v2, v0);
        const float d21 = glm::dot(v2, v1);
        const float denom = d00 * d11 - d01 * d01;
        if (std::abs(denom) < 1e-8f)
            return false;
        v = (d11 * d20 - d01 * d21) / denom;
        w = (d00 * d21 - d01 * d20) / denom;
        u = 1.0f - v - w;
        constexpr float eps = -1e-4f;
        return u >= eps && v >= eps && w >= eps;
    }

    bool NavMesh::BuildFromGeometry(
        const std::vector<glm::vec3> &vertices,
        const std::vector<uint32_t> &indices,
        const NavBuildSettings &settings)
    {
        Clear();
        if (vertices.empty() || indices.size() < 3)
            return false;

        m_Settings = settings;
        const float cellSize = std::max(0.1f, settings.cellSize);
        const float spanX = std::max(cellSize, settings.boundsMax.x - settings.boundsMin.x);
        const float spanZ = std::max(cellSize, settings.boundsMax.z - settings.boundsMin.z);

        m_GridW = std::clamp(static_cast<int32_t>(std::ceil(spanX / cellSize)), 1, 512);
        m_GridH = std::clamp(static_cast<int32_t>(std::ceil(spanZ / cellSize)), 1, 512);

        const size_t totalCells = static_cast<size_t>(m_GridW) * static_cast<size_t>(m_GridH);
        std::vector<float> cellHeights(totalCells, -std::numeric_limits<float>::infinity());
        std::vector<uint8_t> cellWalkable(totalCells, 0);
        std::vector<uint8_t> cellHasSteep(totalCells, 0);
        std::vector<float> cellSteepMaxY(totalCells, -std::numeric_limits<float>::infinity());

        const float minNormalY = std::cos(glm::radians(std::clamp(settings.maxSlopeDegrees, 0.0f, 89.0f)));

        for (size_t i = 0; i + 2 < indices.size(); i += 3)
        {
            const uint32_t i0 = indices[i];
            const uint32_t i1 = indices[i + 1];
            const uint32_t i2 = indices[i + 2];
            if (i0 >= vertices.size() || i1 >= vertices.size() || i2 >= vertices.size())
                continue;

            const glm::vec3 &p0 = vertices[i0];
            const glm::vec3 &p1 = vertices[i1];
            const glm::vec3 &p2 = vertices[i2];

            const glm::vec3 crossN = glm::cross(p1 - p0, p2 - p0);
            const float area2 = glm::length(crossN);
            if (area2 < 1e-6f)
                continue;
            const glm::vec3 normal = crossN / area2;
            const bool triWalkable = normal.y >= minNormalY;

            const float minX = std::min({ p0.x, p1.x, p2.x });
            const float maxX = std::max({ p0.x, p1.x, p2.x });
            const float minZ = std::min({ p0.z, p1.z, p2.z });
            const float maxZ = std::max({ p0.z, p1.z, p2.z });

            const int32_t gx0 = std::clamp(static_cast<int32_t>(std::floor((minX - settings.boundsMin.x) / cellSize)), 0, m_GridW - 1);
            const int32_t gx1 = std::clamp(static_cast<int32_t>(std::floor((maxX - settings.boundsMin.x) / cellSize)), 0, m_GridW - 1);
            const int32_t gz0 = std::clamp(static_cast<int32_t>(std::floor((minZ - settings.boundsMin.z) / cellSize)), 0, m_GridH - 1);
            const int32_t gz1 = std::clamp(static_cast<int32_t>(std::floor((maxZ - settings.boundsMin.z) / cellSize)), 0, m_GridH - 1);

            const glm::vec2 a2(p0.x, p0.z);
            const glm::vec2 b2(p1.x, p1.z);
            const glm::vec2 c2(p2.x, p2.z);

            for (int32_t gz = gz0; gz <= gz1; ++gz)
            {
                const float wz = settings.boundsMin.z + (static_cast<float>(gz) + 0.5f) * cellSize;
                for (int32_t gx = gx0; gx <= gx1; ++gx)
                {
                    const float wx = settings.boundsMin.x + (static_cast<float>(gx) + 0.5f) * cellSize;
                    float u, v, w;
                    if (!PointInTriangle2D({ wx, wz }, a2, b2, c2, u, v, w))
                        continue;

                    const float wy = u * p0.y + v * p1.y + w * p2.y;
                    if (wy < settings.boundsMin.y || wy > settings.boundsMax.y)
                        continue;

                    const size_t cellIdx = static_cast<size_t>(gz) * static_cast<size_t>(m_GridW) + static_cast<size_t>(gx);
                    if (triWalkable)
                    {
                        if (wy > cellHeights[cellIdx])
                        {
                            cellHeights[cellIdx] = wy;
                            cellWalkable[cellIdx] = 1;
                        }
                    }
                    else
                    {
                        cellHasSteep[cellIdx] = 1;
                        cellSteepMaxY[cellIdx] = std::max(cellSteepMaxY[cellIdx], wy);
                    }
                }
            }
        }

        for (size_t idx = 0; idx < totalCells; ++idx)
        {
            if (cellHasSteep[idx])
            {
                if (!cellWalkable[idx] || cellSteepMaxY[idx] > cellHeights[idx] - settings.maxStepHeight)
                {
                    cellWalkable[idx] = 0;
                    if (!std::isfinite(cellHeights[idx]))
                        cellHeights[idx] = cellSteepMaxY[idx];
                }
            }
        }

        FinalizeGridAndLinks(cellHeights, cellWalkable);
        return !m_Nodes.empty();
    }

    bool NavMesh::BuildFromTerrain(
        const TerrainData &terrain,
        const glm::mat4 &worldMatrix,
        const NavBuildSettings &settings)
    {
        Clear();
        if (terrain.resolution < 2 || terrain.heightmap.empty())
            return false;

        m_Settings = settings;
        const float cellSize = std::max(0.1f, settings.cellSize);
        const float spanX = std::max(cellSize, settings.boundsMax.x - settings.boundsMin.x);
        const float spanZ = std::max(cellSize, settings.boundsMax.z - settings.boundsMin.z);

        m_GridW = std::clamp(static_cast<int32_t>(std::ceil(spanX / cellSize)), 1, 512);
        m_GridH = std::clamp(static_cast<int32_t>(std::ceil(spanZ / cellSize)), 1, 512);

        const size_t totalCells = static_cast<size_t>(m_GridW) * static_cast<size_t>(m_GridH);
        std::vector<float> cellHeights(totalCells, 0.0f);
        std::vector<uint8_t> cellWalkable(totalCells, 0);

        const glm::mat4 invWorld = glm::inverse(worldMatrix);
        const float maxTanSlope = std::tan(glm::radians(std::clamp(settings.maxSlopeDegrees, 0.0f, 89.0f)));

        for (int32_t gz = 0; gz < m_GridH; ++gz)
        {
            const float wz = settings.boundsMin.z + (static_cast<float>(gz) + 0.5f) * cellSize;
            for (int32_t gx = 0; gx < m_GridW; ++gx)
            {
                const float wx = settings.boundsMin.x + (static_cast<float>(gx) + 0.5f) * cellSize;
                const glm::vec3 localPt = glm::vec3(invWorld * glm::vec4(wx, 0.0f, wz, 1.0f));
                const float h = terrain.SampleHeight(localPt.x, localPt.z);
                const float hx = terrain.SampleHeight(localPt.x + cellSize, localPt.z);
                const float hz = terrain.SampleHeight(localPt.x, localPt.z + cellSize);
                const float slope = std::sqrt(((hx - h) / cellSize) * ((hx - h) / cellSize) + ((hz - h) / cellSize) * ((hz - h) / cellSize));

                const glm::vec3 worldPt = glm::vec3(worldMatrix * glm::vec4(localPt.x, h, localPt.z, 1.0f));
                const size_t idx = static_cast<size_t>(gz) * static_cast<size_t>(m_GridW) + static_cast<size_t>(gx);
                cellHeights[idx] = worldPt.y;
                cellWalkable[idx] = (slope <= maxTanSlope) ? 1 : 0;
            }
        }

        FinalizeGridAndLinks(cellHeights, cellWalkable);
        return !m_Nodes.empty();
    }

    void NavMesh::FinalizeGridAndLinks(const std::vector<float> &cellHeights, const std::vector<uint8_t> &cellWalkable)
    {
        const size_t totalCells = static_cast<size_t>(m_GridW) * static_cast<size_t>(m_GridH);
        const float cellSize = std::max(0.1f, m_Settings.cellSize);

        // Agent radius erosion near unwalkable obstacle cells and steep height jumps
        std::vector<uint8_t> finalWalkable = cellWalkable;
        int32_t erodeCells = (m_Settings.agentRadius > 0.01f)
            ? std::max(1, static_cast<int32_t>(std::round(m_Settings.agentRadius / cellSize)))
            : 0;
        erodeCells = std::min(erodeCells, std::max(0, std::min(m_GridW, m_GridH) / 4));
        if (erodeCells > 0)
        {
            for (int32_t gz = 0; gz < m_GridH; ++gz)
            {
                for (int32_t gx = 0; gx < m_GridW; ++gx)
                {
                    const size_t idx = static_cast<size_t>(gz) * static_cast<size_t>(m_GridW) + static_cast<size_t>(gx);
                    if (!cellWalkable[idx])
                        continue;

                    bool nearObstacle = false;
                    for (int32_t dz = -erodeCells; dz <= erodeCells && !nearObstacle; ++dz)
                    {
                        for (int32_t dx = -erodeCells; dx <= erodeCells; ++dx)
                        {
                            if (dx == 0 && dz == 0)
                                continue;
                            const int32_t nx = gx + dx;
                            const int32_t nz = gz + dz;
                            if (nx < 0 || nx >= m_GridW || nz < 0 || nz >= m_GridH)
                                continue;
                            const size_t nIdx = static_cast<size_t>(nz) * static_cast<size_t>(m_GridW) + static_cast<size_t>(nx);
                            if (!cellWalkable[nIdx] && std::isfinite(cellHeights[nIdx]))
                            {
                                nearObstacle = true;
                                break;
                            }
                            if (cellWalkable[nIdx] && std::isfinite(cellHeights[nIdx]) && std::abs(cellHeights[nIdx] - cellHeights[idx]) > m_Settings.maxStepHeight)
                            {
                                nearObstacle = true;
                                break;
                            }
                        }
                    }
                    if (nearObstacle)
                        finalWalkable[idx] = 0;
                }
            }
        }

        m_CellToNode.assign(totalCells, -1);
        m_Nodes.clear();

        for (int32_t gz = 0; gz < m_GridH; ++gz)
        {
            const float wz = m_Settings.boundsMin.z + (static_cast<float>(gz) + 0.5f) * cellSize;
            for (int32_t gx = 0; gx < m_GridW; ++gx)
            {
                const size_t idx = static_cast<size_t>(gz) * static_cast<size_t>(m_GridW) + static_cast<size_t>(gx);
                if (!finalWalkable[idx] || !std::isfinite(cellHeights[idx]))
                    continue;

                const float wx = m_Settings.boundsMin.x + (static_cast<float>(gx) + 0.5f) * cellSize;
                NavNode node;
                node.center = { wx, cellHeights[idx], wz };
                node.gx = gx;
                node.gz = gz;
                node.walkable = true;
                m_CellToNode[idx] = static_cast<int32_t>(m_Nodes.size());
                m_Nodes.push_back(std::move(node));
            }
        }

        constexpr int32_t kDirs[8][2] = {
            { 1, 0 }, { -1, 0 }, { 0, 1 }, { 0, -1 },
            { 1, 1 }, { 1, -1 }, { -1, 1 }, { -1, -1 }
        };

        for (size_t i = 0; i < m_Nodes.size(); ++i)
        {
            NavNode &n = m_Nodes[i];
            for (const auto &d : kDirs)
            {
                const int32_t nx = n.gx + d[0];
                const int32_t nz = n.gz + d[1];
                if (nx < 0 || nx >= m_GridW || nz < 0 || nz >= m_GridH)
                    continue;

                const int32_t neighborIdx = m_CellToNode[static_cast<size_t>(nz) * static_cast<size_t>(m_GridW) + static_cast<size_t>(nx)];
                if (neighborIdx < 0)
                    continue;

                // Prevent corner-cutting on diagonals
                if (d[0] != 0 && d[1] != 0)
                {
                    const int32_t c1 = m_CellToNode[static_cast<size_t>(n.gz) * static_cast<size_t>(m_GridW) + static_cast<size_t>(nx)];
                    const int32_t c2 = m_CellToNode[static_cast<size_t>(nz) * static_cast<size_t>(m_GridW) + static_cast<size_t>(n.gx)];
                    if (c1 < 0 || c2 < 0)
                        continue;
                }

                const NavNode &nb = m_Nodes[static_cast<size_t>(neighborIdx)];
                if (std::abs(nb.center.y - n.center.y) > m_Settings.maxStepHeight)
                    continue;

                n.neighbors.push_back(neighborIdx);
                n.neighborCosts.push_back(glm::length(nb.center - n.center));
            }
        }
    }

    int32_t NavMesh::FindNearestNode(const glm::vec3 &worldPos, float maxSearchRadius) const
    {
        if (m_Nodes.empty())
            return -1;

        const float cellSize = std::max(0.1f, m_Settings.cellSize);
        const int32_t cgx = std::clamp(static_cast<int32_t>(std::floor((worldPos.x - m_Settings.boundsMin.x) / cellSize)), 0, m_GridW - 1);
        const int32_t cgz = std::clamp(static_cast<int32_t>(std::floor((worldPos.z - m_Settings.boundsMin.z) / cellSize)), 0, m_GridH - 1);
        const int32_t radiusCells = std::max(1, static_cast<int32_t>(std::ceil(maxSearchRadius / cellSize)));

        int32_t bestIdx = -1;
        float bestDistSq = maxSearchRadius * maxSearchRadius;

        const int32_t x0 = std::max(0, cgx - radiusCells);
        const int32_t x1 = std::min(m_GridW - 1, cgx + radiusCells);
        const int32_t z0 = std::max(0, cgz - radiusCells);
        const int32_t z1 = std::min(m_GridH - 1, cgz + radiusCells);

        for (int32_t gz = z0; gz <= z1; ++gz)
        {
            for (int32_t gx = x0; gx <= x1; ++gx)
            {
                const int32_t nodeIdx = m_CellToNode[static_cast<size_t>(gz) * static_cast<size_t>(m_GridW) + static_cast<size_t>(gx)];
                if (nodeIdx < 0)
                    continue;
                const glm::vec3 diff = m_Nodes[static_cast<size_t>(nodeIdx)].center - worldPos;
                const float d2 = glm::dot(diff, diff);
                if (d2 < bestDistSq)
                {
                    bestDistSq = d2;
                    bestIdx = nodeIdx;
                }
            }
        }
        return bestIdx;
    }

    size_t NavMesh::GetEdgeCount() const
    {
        size_t count = 0;
        for (const auto &n : m_Nodes)
            count += n.neighbors.size();
        return count / 2;
    }

    bool NavMesh::IsPointWalkable(const glm::vec3 &worldPos, float &outHeight) const
    {
        if (m_Nodes.empty() || m_GridW <= 0 || m_GridH <= 0)
            return false;

        const float cellSize = std::max(0.1f, m_Settings.cellSize);
        const int32_t gx = static_cast<int32_t>(std::floor((worldPos.x - m_Settings.boundsMin.x) / cellSize));
        const int32_t gz = static_cast<int32_t>(std::floor((worldPos.z - m_Settings.boundsMin.z) / cellSize));
        if (gx < 0 || gx >= m_GridW || gz < 0 || gz >= m_GridH)
            return false;

        const int32_t nodeIdx = m_CellToNode[static_cast<size_t>(gz) * static_cast<size_t>(m_GridW) + static_cast<size_t>(gx)];
        if (nodeIdx < 0)
            return false;

        outHeight = m_Nodes[static_cast<size_t>(nodeIdx)].center.y;
        return true;
    }

    bool NavMesh::SampleNearestPoint(const glm::vec3 &worldPos, glm::vec3 &outNearest, float maxSearchRadius) const
    {
        const int32_t idx = FindNearestNode(worldPos, maxSearchRadius);
        if (idx < 0)
            return false;
        outNearest = m_Nodes[static_cast<size_t>(idx)].center;
        return true;
    }

    bool NavMesh::HasLineOfSight(int32_t nodeA, int32_t nodeB) const
    {
        if (nodeA < 0 || nodeB < 0 || nodeA >= static_cast<int32_t>(m_Nodes.size()) || nodeB >= static_cast<int32_t>(m_Nodes.size()))
            return false;

        int32_t x0 = m_Nodes[static_cast<size_t>(nodeA)].gx;
        int32_t z0 = m_Nodes[static_cast<size_t>(nodeA)].gz;
        const int32_t x1 = m_Nodes[static_cast<size_t>(nodeB)].gx;
        const int32_t z1 = m_Nodes[static_cast<size_t>(nodeB)].gz;

        int32_t dx = std::abs(x1 - x0);
        int32_t dz = std::abs(z1 - z0);
        const int32_t sx = x0 < x1 ? 1 : -1;
        const int32_t sz = z0 < z1 ? 1 : -1;
        int32_t err = dx - dz;

        float prevY = m_Nodes[static_cast<size_t>(nodeA)].center.y;
        while (true)
        {
            if (x0 < 0 || x0 >= m_GridW || z0 < 0 || z0 >= m_GridH)
                return false;
            const int32_t cur = m_CellToNode[static_cast<size_t>(z0) * static_cast<size_t>(m_GridW) + static_cast<size_t>(x0)];
            if (cur < 0)
                return false;
            const float curY = m_Nodes[static_cast<size_t>(cur)].center.y;
            if (std::abs(curY - prevY) > m_Settings.maxStepHeight)
                return false;
            prevY = curY;

            if (x0 == x1 && z0 == z1)
                break;

            const int32_t prevX = x0;
            const int32_t prevZ = z0;
            const int32_t e2 = 2 * err;
            if (e2 > -dz) { err -= dz; x0 += sx; }
            if (e2 < dx)  { err += dx; z0 += sz; }

            // Prevent diagonal string-pulling from cutting corners across blocked cardinal cells
            if (x0 != prevX && z0 != prevZ)
            {
                if (x0 < 0 || x0 >= m_GridW || z0 < 0 || z0 >= m_GridH)
                    return false;
                const int32_t c1 = m_CellToNode[static_cast<size_t>(prevZ) * static_cast<size_t>(m_GridW) + static_cast<size_t>(x0)];
                const int32_t c2 = m_CellToNode[static_cast<size_t>(z0) * static_cast<size_t>(m_GridW) + static_cast<size_t>(prevX)];
                if (c1 < 0 || c2 < 0)
                    return false;
            }
        }
        return true;
    }

    bool NavMesh::FindPath(const glm::vec3 &start, const glm::vec3 &goal, std::vector<glm::vec3> &outPath, bool smoothPath) const
    {
        outPath.clear();
        const int32_t startNode = FindNearestNode(start);
        const int32_t goalNode = FindNearestNode(goal);
        if (startNode < 0 || goalNode < 0)
            return false;

        if (startNode == goalNode)
        {
            outPath.push_back(m_Nodes[static_cast<size_t>(goalNode)].center);
            return true;
        }

        const size_t n = m_Nodes.size();
        std::vector<float> gScore(n, std::numeric_limits<float>::infinity());
        std::vector<int32_t> cameFrom(n, -1);
        std::vector<uint8_t> closed(n, 0);

        using PQItem = std::pair<float, int32_t>;
        std::priority_queue<PQItem, std::vector<PQItem>, std::greater<PQItem>> open;

        const glm::vec3 goalPos = m_Nodes[static_cast<size_t>(goalNode)].center;
        gScore[static_cast<size_t>(startNode)] = 0.0f;
        open.push({ glm::length(m_Nodes[static_cast<size_t>(startNode)].center - goalPos), startNode });

        bool found = false;
        while (!open.empty())
        {
            const int32_t cur = open.top().second;
            open.pop();

            if (closed[static_cast<size_t>(cur)])
                continue;
            closed[static_cast<size_t>(cur)] = 1;

            if (cur == goalNode)
            {
                found = true;
                break;
            }

            const NavNode &node = m_Nodes[static_cast<size_t>(cur)];
            const float curG = gScore[static_cast<size_t>(cur)];

            for (size_t i = 0; i < node.neighbors.size(); ++i)
            {
                const int32_t nb = node.neighbors[i];
                if (closed[static_cast<size_t>(nb)])
                    continue;

                const float tentativeG = curG + node.neighborCosts[i];
                if (tentativeG < gScore[static_cast<size_t>(nb)])
                {
                    cameFrom[static_cast<size_t>(nb)] = cur;
                    gScore[static_cast<size_t>(nb)] = tentativeG;
                    const float h = glm::length(m_Nodes[static_cast<size_t>(nb)].center - goalPos);
                    open.push({ tentativeG + h, nb });
                }
            }
        }

        if (!found)
            return false;

        std::vector<int32_t> nodePath;
        for (int32_t cur = goalNode; cur != -1; cur = cameFrom[static_cast<size_t>(cur)])
        {
            nodePath.push_back(cur);
        }
        std::reverse(nodePath.begin(), nodePath.end());

        // String-pulling / line-of-sight path smoothing
        if (smoothPath && nodePath.size() > 2)
        {
            std::vector<int32_t> smoothed;
            smoothed.push_back(nodePath.front());
            size_t anchor = 0;
            while (anchor + 1 < nodePath.size())
            {
                size_t farthest = anchor + 1;
                for (size_t test = nodePath.size() - 1; test > anchor + 1; --test)
                {
                    if (HasLineOfSight(nodePath[anchor], nodePath[test]))
                    {
                        farthest = test;
                        break;
                    }
                }
                smoothed.push_back(nodePath[farthest]);
                anchor = farthest;
            }
            nodePath.swap(smoothed);
        }

        outPath.reserve(nodePath.size());
        for (int32_t id : nodePath)
        {
            outPath.push_back(m_Nodes[static_cast<size_t>(id)].center);
        }
        return true;
    }

    void NavMesh::DrawDebug(DebugRenderer &dbg, const glm::vec4 &color) const
    {
        for (size_t i = 0; i < m_Nodes.size(); ++i)
        {
            const NavNode &n = m_Nodes[i];
            const glm::vec3 pA = n.center + glm::vec3(0.0f, 0.05f, 0.0f);
            for (int32_t nbIdx : n.neighbors)
            {
                if (nbIdx > static_cast<int32_t>(i))
                {
                    const glm::vec3 pB = m_Nodes[static_cast<size_t>(nbIdx)].center + glm::vec3(0.0f, 0.05f, 0.0f);
                    dbg.DrawLine(pA, pB, color);
                }
            }
        }
    }
}
