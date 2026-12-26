// Copyright (c) 2026 Evangelion Manuhutu

#include "ignite_pch.hpp"
#include "nav_mesh.hpp"
#include "ignite/graphics/renderer/debug/debug_renderer.hpp"
#include "ignite/terrain/terrain.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <queue>
#include <random>

namespace ignite
{
    void NavMesh::Clear()
    {
        m_Nodes.clear();
        m_CellToNode.clear();
        m_DynamicBlockCount.clear();
        m_DynamicObstacles.clear();
        m_GridW = 0;
        m_GridH = 0;
        ++m_TopologyRevision;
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

        auto rasterizePass = [&](bool walkablePass)
        {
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
                if (triWalkable != walkablePass)
                    continue;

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
                        if (walkablePass)
                        {
                            if (wy > cellHeights[cellIdx])
                            {
                                cellHeights[cellIdx] = wy;
                                cellWalkable[cellIdx] = 1;
                            }
                        }
                        else
                        {
                            if (!cellWalkable[cellIdx])
                            {
                                cellHasSteep[cellIdx] = 1;
                                cellSteepMaxY[cellIdx] = std::max(cellSteepMaxY[cellIdx], wy);
                            }
                            else if (wy > cellHeights[cellIdx] + 0.05f && wy < cellHeights[cellIdx] + settings.agentHeight)
                            {
                                // Only block walkable cells when non-walkable geometry genuinely intrudes
                                // into agent standing headroom above the surface (ignore undersides of thin ramps/stairs
                                // and high ceilings above agentHeight).
                                cellHasSteep[cellIdx] = 1;
                                cellSteepMaxY[cellIdx] = std::max(cellSteepMaxY[cellIdx], wy);
                            }
                        }
                    }
                }
            }
        };

        // Pass 1: Walkable top surfaces; Pass 2: Steep obstacles and low overhangs.
        rasterizePass(true);
        rasterizePass(false);

        for (size_t idx = 0; idx < totalCells; ++idx)
        {
            if (cellHasSteep[idx])
            {
                cellWalkable[idx] = 0;
                if (!std::isfinite(cellHeights[idx]))
                    cellHeights[idx] = cellSteepMaxY[idx];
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
        const float maxTanSlope = std::tan(glm::radians(std::clamp(m_Settings.maxSlopeDegrees, 0.0f, 89.0f)));
        auto allowedDeltaY = [&](float distXZ) -> float
        {
            return std::max(m_Settings.maxStepHeight, distXZ * maxTanSlope + 0.05f);
        };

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
                            const float distXZ = std::sqrt(static_cast<float>(dx * dx + dz * dz)) * cellSize;
                            if (cellWalkable[nIdx] && std::isfinite(cellHeights[nIdx]) && std::abs(cellHeights[nIdx] - cellHeights[idx]) > allowedDeltaY(distXZ))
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
        m_DynamicBlockCount.clear();
        m_DynamicObstacles.clear();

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

        m_DynamicBlockCount.assign(m_Nodes.size(), 0);
        RebuildLinksInRegion(0, 0, m_GridW - 1, m_GridH - 1);
        ++m_TopologyRevision;
    }

    void NavMesh::RebuildLinksInRegion(int32_t gx0, int32_t gz0, int32_t gx1, int32_t gz1)
    {
        if (m_Nodes.empty() || m_GridW <= 0 || m_GridH <= 0)
            return;

        const int32_t x0 = std::clamp(gx0, 0, m_GridW - 1);
        const int32_t z0 = std::clamp(gz0, 0, m_GridH - 1);
        const int32_t x1 = std::clamp(gx1, 0, m_GridW - 1);
        const int32_t z1 = std::clamp(gz1, 0, m_GridH - 1);

        const float cellSize = std::max(0.1f, m_Settings.cellSize);
        const float maxTanSlope = std::tan(glm::radians(std::clamp(m_Settings.maxSlopeDegrees, 0.0f, 89.0f)));
        auto allowedDeltaY = [&](float distXZ) -> float
        {
            return std::max(m_Settings.maxStepHeight, distXZ * maxTanSlope + 0.05f);
        };

        constexpr int32_t kDirs[8][2] = {
            { 1, 0 }, { -1, 0 }, { 0, 1 }, { 0, -1 },
            { 1, 1 }, { 1, -1 }, { -1, 1 }, { -1, -1 }
        };

        for (int32_t gz = z0; gz <= z1; ++gz)
        {
            for (int32_t gx = x0; gx <= x1; ++gx)
            {
                const int32_t nodeIdx = m_CellToNode[static_cast<size_t>(gz) * static_cast<size_t>(m_GridW) + static_cast<size_t>(gx)];
                if (nodeIdx < 0)
                    continue;

                NavNode &n = m_Nodes[static_cast<size_t>(nodeIdx)];
                n.neighbors.clear();
                n.neighborCosts.clear();
                if (!n.walkable)
                    continue;

                for (const auto &d : kDirs)
                {
                    const int32_t nx = n.gx + d[0];
                    const int32_t nz = n.gz + d[1];
                    if (nx < 0 || nx >= m_GridW || nz < 0 || nz >= m_GridH)
                        continue;

                    const int32_t neighborIdx = m_CellToNode[static_cast<size_t>(nz) * static_cast<size_t>(m_GridW) + static_cast<size_t>(nx)];
                    if (neighborIdx < 0 || !m_Nodes[static_cast<size_t>(neighborIdx)].walkable)
                        continue;

                    // Prevent corner-cutting on diagonals
                    if (d[0] != 0 && d[1] != 0)
                    {
                        const int32_t c1 = m_CellToNode[static_cast<size_t>(n.gz) * static_cast<size_t>(m_GridW) + static_cast<size_t>(nx)];
                        const int32_t c2 = m_CellToNode[static_cast<size_t>(nz) * static_cast<size_t>(m_GridW) + static_cast<size_t>(n.gx)];
                        if (c1 < 0 || c2 < 0 || !m_Nodes[static_cast<size_t>(c1)].walkable || !m_Nodes[static_cast<size_t>(c2)].walkable)
                            continue;
                    }

                    const NavNode &nb = m_Nodes[static_cast<size_t>(neighborIdx)];
                    const float distXZ = std::sqrt(static_cast<float>(d[0] * d[0] + d[1] * d[1])) * cellSize;
                    if (std::abs(nb.center.y - n.center.y) > allowedDeltaY(distXZ))
                        continue;

                    n.neighbors.push_back(neighborIdx);
                    n.neighborCosts.push_back(glm::length(nb.center - n.center));
                }
            }
        }

        // Compute connected components and prune tiny isolated islands (e.g., tops of pillars/bumpers/walls)
        std::vector<size_t> compSizes;
        for (size_t i = 0; i < m_Nodes.size(); ++i)
            m_Nodes[i].componentId = -1;

        std::queue<int32_t> bfs;
        for (size_t i = 0; i < m_Nodes.size(); ++i)
        {
            if (!m_Nodes[i].walkable || m_Nodes[i].componentId >= 0)
                continue;
            const int32_t compId = static_cast<int32_t>(compSizes.size());
            size_t count = 0;
            m_Nodes[i].componentId = compId;
            bfs.push(static_cast<int32_t>(i));
            while (!bfs.empty())
            {
                const int32_t cur = bfs.front();
                bfs.pop();
                ++count;
                for (int32_t nb : m_Nodes[static_cast<size_t>(cur)].neighbors)
                {
                    if (nb >= 0 && m_Nodes[static_cast<size_t>(nb)].walkable && m_Nodes[static_cast<size_t>(nb)].componentId < 0)
                    {
                        m_Nodes[static_cast<size_t>(nb)].componentId = compId;
                        bfs.push(nb);
                    }
                }
            }
            compSizes.push_back(count);
        }

        size_t maxCompSize = 0;
        for (size_t sz : compSizes)
            maxCompSize = std::max(maxCompSize, sz);

        if (maxCompSize >= 64)
        {
            for (size_t i = 0; i < m_Nodes.size(); ++i)
            {
                NavNode &n = m_Nodes[i];
                if (!n.walkable || n.componentId < 0)
                    continue;
                if (compSizes[static_cast<size_t>(n.componentId)] < 24)
                {
                    n.walkable = false;
                    n.neighbors.clear();
                    n.neighborCosts.clear();
                    const size_t cellIdx = static_cast<size_t>(n.gz) * static_cast<size_t>(m_GridW) + static_cast<size_t>(n.gx);
                    if (cellIdx < m_CellToNode.size())
                        m_CellToNode[cellIdx] = -1;
                }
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
                if (nodeIdx < 0 || !m_Nodes[static_cast<size_t>(nodeIdx)].walkable)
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
        if (nodeIdx < 0 || !m_Nodes[static_cast<size_t>(nodeIdx)].walkable)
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

        const float cellSize = std::max(0.1f, m_Settings.cellSize);
        const float maxTanSlope = std::tan(glm::radians(std::clamp(m_Settings.maxSlopeDegrees, 0.0f, 89.0f)));
        auto allowedDeltaY = [&](float distXZ) -> float
        {
            return std::max(m_Settings.maxStepHeight, distXZ * maxTanSlope + 0.05f);
        };

        float prevY = m_Nodes[static_cast<size_t>(nodeA)].center.y;
        int32_t prevCellX = x0;
        int32_t prevCellZ = z0;
        while (true)
        {
            if (x0 < 0 || x0 >= m_GridW || z0 < 0 || z0 >= m_GridH)
                return false;
            const int32_t cur = m_CellToNode[static_cast<size_t>(z0) * static_cast<size_t>(m_GridW) + static_cast<size_t>(x0)];
            if (cur < 0 || !m_Nodes[static_cast<size_t>(cur)].walkable)
                return false;
            const float curY = m_Nodes[static_cast<size_t>(cur)].center.y;
            const float stepDistXZ = std::sqrt(static_cast<float>((x0 - prevCellX) * (x0 - prevCellX) + (z0 - prevCellZ) * (z0 - prevCellZ))) * cellSize;
            if (stepDistXZ > 0.0f && std::abs(curY - prevY) > allowedDeltaY(stepDistXZ))
                return false;
            prevY = curY;
            prevCellX = x0;
            prevCellZ = z0;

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
                if (c1 < 0 || c2 < 0 || !m_Nodes[static_cast<size_t>(c1)].walkable || !m_Nodes[static_cast<size_t>(c2)].walkable)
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
                if (closed[static_cast<size_t>(nb)] || !m_Nodes[static_cast<size_t>(nb)].walkable)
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

    void NavMesh::ApplyObstacleDelta(const NavDynamicObstacle &obs, int delta)
    {
        if (m_Nodes.empty() || m_GridW <= 0 || m_GridH <= 0 || delta == 0)
            return;

        if (m_DynamicBlockCount.size() != m_Nodes.size())
            m_DynamicBlockCount.assign(m_Nodes.size(), 0);

        const float cellSize = std::max(0.1f, m_Settings.cellSize);
        const float pad = std::max(0.0f, m_Settings.agentRadius * 0.5f);

        float minX, maxX, minZ, maxZ;
        if (obs.isCircle)
        {
            const float r = std::max(0.0f, obs.radius) + pad;
            minX = obs.center.x - r;
            maxX = obs.center.x + r;
            minZ = obs.center.z - r;
            maxZ = obs.center.z + r;
        }
        else
        {
            minX = std::min(obs.minBounds.x, obs.maxBounds.x) - pad;
            maxX = std::max(obs.minBounds.x, obs.maxBounds.x) + pad;
            minZ = std::min(obs.minBounds.z, obs.maxBounds.z) - pad;
            maxZ = std::max(obs.minBounds.z, obs.maxBounds.z) + pad;
        }

        const int32_t gx0 = std::clamp(static_cast<int32_t>(std::floor((minX - m_Settings.boundsMin.x) / cellSize)), 0, m_GridW - 1);
        const int32_t gx1 = std::clamp(static_cast<int32_t>(std::floor((maxX - m_Settings.boundsMin.x) / cellSize)), 0, m_GridW - 1);
        const int32_t gz0 = std::clamp(static_cast<int32_t>(std::floor((minZ - m_Settings.boundsMin.z) / cellSize)), 0, m_GridH - 1);
        const int32_t gz1 = std::clamp(static_cast<int32_t>(std::floor((maxZ - m_Settings.boundsMin.z) / cellSize)), 0, m_GridH - 1);

        const float rSq = obs.isCircle ? ((std::max(0.0f, obs.radius) + pad) * (std::max(0.0f, obs.radius) + pad)) : 0.0f;

        for (int32_t gz = gz0; gz <= gz1; ++gz)
        {
            for (int32_t gx = gx0; gx <= gx1; ++gx)
            {
                const int32_t nodeIdx = m_CellToNode[static_cast<size_t>(gz) * static_cast<size_t>(m_GridW) + static_cast<size_t>(gx)];
                if (nodeIdx < 0)
                    continue;

                const NavNode &n = m_Nodes[static_cast<size_t>(nodeIdx)];
                if (obs.isCircle)
                {
                    const float dx = n.center.x - obs.center.x;
                    const float dz = n.center.z - obs.center.z;
                    if (dx * dx + dz * dz > rSq)
                        continue;
                }
                else
                {
                    const float minY = std::min(obs.minBounds.y, obs.maxBounds.y) - m_Settings.agentHeight * 0.5f;
                    const float maxY = std::max(obs.minBounds.y, obs.maxBounds.y) + m_Settings.maxStepHeight;
                    if (n.center.y < minY || n.center.y > maxY)
                        continue;
                }

                uint16_t &cnt = m_DynamicBlockCount[static_cast<size_t>(nodeIdx)];
                if (delta > 0)
                {
                    if (cnt < std::numeric_limits<uint16_t>::max())
                        cnt += static_cast<uint16_t>(delta);
                }
                else
                {
                    const uint16_t dec = static_cast<uint16_t>(-delta);
                    cnt = (cnt > dec) ? (cnt - dec) : 0;
                }
                m_Nodes[static_cast<size_t>(nodeIdx)].walkable = (cnt == 0);
            }
        }

        RebuildLinksInRegion(gx0 - 1, gz0 - 1, gx1 + 1, gz1 + 1);
        ++m_TopologyRevision;
    }

    uint32_t NavMesh::AddDynamicObstacleAABB(const glm::vec3 &minBounds, const glm::vec3 &maxBounds)
    {
        NavDynamicObstacle obs;
        obs.id = m_NextObstacleId++;
        obs.isCircle = false;
        obs.minBounds = minBounds;
        obs.maxBounds = maxBounds;
        ApplyObstacleDelta(obs, +1);
        m_DynamicObstacles.push_back(obs);
        return obs.id;
    }

    uint32_t NavMesh::AddDynamicObstacleCircle(const glm::vec3 &center, float radius)
    {
        NavDynamicObstacle obs;
        obs.id = m_NextObstacleId++;
        obs.isCircle = true;
        obs.center = center;
        obs.radius = std::max(0.0f, radius);
        ApplyObstacleDelta(obs, +1);
        m_DynamicObstacles.push_back(obs);
        return obs.id;
    }

    bool NavMesh::UpdateDynamicObstacleAABB(uint32_t id, const glm::vec3 &minBounds, const glm::vec3 &maxBounds)
    {
        for (auto &obs : m_DynamicObstacles)
        {
            if (obs.id == id)
            {
                ApplyObstacleDelta(obs, -1);
                obs.isCircle = false;
                obs.minBounds = minBounds;
                obs.maxBounds = maxBounds;
                ApplyObstacleDelta(obs, +1);
                return true;
            }
        }
        return false;
    }

    bool NavMesh::UpdateDynamicObstacleCircle(uint32_t id, const glm::vec3 &center, float radius)
    {
        for (auto &obs : m_DynamicObstacles)
        {
            if (obs.id == id)
            {
                ApplyObstacleDelta(obs, -1);
                obs.isCircle = true;
                obs.center = center;
                obs.radius = std::max(0.0f, radius);
                ApplyObstacleDelta(obs, +1);
                return true;
            }
        }
        return false;
    }

    bool NavMesh::RemoveDynamicObstacle(uint32_t id)
    {
        for (auto it = m_DynamicObstacles.begin(); it != m_DynamicObstacles.end(); ++it)
        {
            if (it->id == id)
            {
                ApplyObstacleDelta(*it, -1);
                m_DynamicObstacles.erase(it);
                return true;
            }
        }
        return false;
    }

    void NavMesh::ClearDynamicObstacles()
    {
        if (m_DynamicObstacles.empty())
            return;
        for (const auto &obs : m_DynamicObstacles)
            ApplyObstacleDelta(obs, -1);
        m_DynamicObstacles.clear();
    }

    bool NavMesh::Raycast2D(const glm::vec3 &start, const glm::vec3 &end, glm::vec3 &outHitPos) const
    {
        if (m_Nodes.empty() || m_GridW <= 0 || m_GridH <= 0)
            return false;

        const float cellSize = std::max(0.1f, m_Settings.cellSize);
        int32_t x0 = static_cast<int32_t>(std::floor((start.x - m_Settings.boundsMin.x) / cellSize));
        int32_t z0 = static_cast<int32_t>(std::floor((start.z - m_Settings.boundsMin.z) / cellSize));
        const int32_t x1 = static_cast<int32_t>(std::floor((end.x - m_Settings.boundsMin.x) / cellSize));
        const int32_t z1 = static_cast<int32_t>(std::floor((end.z - m_Settings.boundsMin.z) / cellSize));

        const int32_t dx = std::abs(x1 - x0);
        const int32_t dz = std::abs(z1 - z0);
        const int32_t sx = x0 < x1 ? 1 : -1;
        const int32_t sz = z0 < z1 ? 1 : -1;
        int32_t err = dx - dz;
        const int32_t maxSteps = dx + dz + 2;
        const float totalLen = std::max(1e-4f, glm::length(glm::vec2(end.x - start.x, end.z - start.z)));

        const float maxTanSlope = std::tan(glm::radians(std::clamp(m_Settings.maxSlopeDegrees, 0.0f, 89.0f)));
        auto allowedDeltaY = [&](float distXZ) -> float
        {
            return std::max(m_Settings.maxStepHeight, distXZ * maxTanSlope + 0.05f);
        };

        float prevY = start.y;
        int32_t prevCellX = x0;
        int32_t prevCellZ = z0;
        bool hasPrevWalkable = false;

        for (int32_t step = 0; step < maxSteps; ++step)
        {
            const float cellWorldX = m_Settings.boundsMin.x + (static_cast<float>(x0) + 0.5f) * cellSize;
            const float cellWorldZ = m_Settings.boundsMin.z + (static_cast<float>(z0) + 0.5f) * cellSize;
            const float t = std::clamp(glm::length(glm::vec2(cellWorldX - start.x, cellWorldZ - start.z)) / totalLen, 0.0f, 1.0f);

            if (x0 < 0 || x0 >= m_GridW || z0 < 0 || z0 >= m_GridH)
            {
                outHitPos = glm::mix(start, end, t);
                return true;
            }

            const int32_t nodeIdx = m_CellToNode[static_cast<size_t>(z0) * static_cast<size_t>(m_GridW) + static_cast<size_t>(x0)];
            if (nodeIdx < 0 || !m_Nodes[static_cast<size_t>(nodeIdx)].walkable)
            {
                outHitPos = glm::vec3(cellWorldX, glm::mix(start.y, end.y, t), cellWorldZ);
                return true;
            }

            const float curY = m_Nodes[static_cast<size_t>(nodeIdx)].center.y;
            const float stepDistXZ = std::sqrt(static_cast<float>((x0 - prevCellX) * (x0 - prevCellX) + (z0 - prevCellZ) * (z0 - prevCellZ))) * cellSize;
            if (hasPrevWalkable && stepDistXZ > 0.0f && std::abs(curY - prevY) > allowedDeltaY(stepDistXZ))
            {
                outHitPos = glm::vec3(cellWorldX, curY, cellWorldZ);
                return true;
            }
            prevY = curY;
            prevCellX = x0;
            prevCellZ = z0;
            hasPrevWalkable = true;

            if (x0 == x1 && z0 == z1)
                return false;

            const int32_t prevX = x0;
            const int32_t prevZ = z0;
            const int32_t e2 = 2 * err;
            if (e2 > -dz) { err -= dz; x0 += sx; }
            if (e2 < dx)  { err += dx; z0 += sz; }

            if (x0 != prevX && z0 != prevZ && x0 >= 0 && x0 < m_GridW && z0 >= 0 && z0 < m_GridH)
            {
                const int32_t c1 = m_CellToNode[static_cast<size_t>(prevZ) * static_cast<size_t>(m_GridW) + static_cast<size_t>(x0)];
                const int32_t c2 = m_CellToNode[static_cast<size_t>(z0) * static_cast<size_t>(m_GridW) + static_cast<size_t>(prevX)];
                if (c1 < 0 || c2 < 0 || !m_Nodes[static_cast<size_t>(c1)].walkable || !m_Nodes[static_cast<size_t>(c2)].walkable)
                {
                    outHitPos = glm::vec3(
                        m_Settings.boundsMin.x + (static_cast<float>(x0) + 0.5f) * cellSize,
                        prevY,
                        m_Settings.boundsMin.z + (static_cast<float>(z0) + 0.5f) * cellSize);
                    return true;
                }
            }
        }
        return false;
    }

    bool NavMesh::FindRandomPointInRadius(const glm::vec3 &center, float radius, glm::vec3 &outPoint, uint32_t *rngState) const
    {
        if (m_Nodes.empty() || radius <= 0.0f)
            return false;

        const float cellSize = std::max(0.1f, m_Settings.cellSize);
        const float rSq = radius * radius;
        const int32_t gx0 = std::clamp(static_cast<int32_t>(std::floor((center.x - radius - m_Settings.boundsMin.x) / cellSize)), 0, m_GridW - 1);
        const int32_t gx1 = std::clamp(static_cast<int32_t>(std::floor((center.x + radius - m_Settings.boundsMin.x) / cellSize)), 0, m_GridW - 1);
        const int32_t gz0 = std::clamp(static_cast<int32_t>(std::floor((center.z - radius - m_Settings.boundsMin.z) / cellSize)), 0, m_GridH - 1);
        const int32_t gz1 = std::clamp(static_cast<int32_t>(std::floor((center.z + radius - m_Settings.boundsMin.z) / cellSize)), 0, m_GridH - 1);

        const int32_t startNode = FindNearestNode(center, std::max(2.0f, radius));
        const int32_t startComp = (startNode >= 0) ? m_Nodes[static_cast<size_t>(startNode)].componentId : -1;

        std::vector<int32_t> candidates;
        candidates.reserve(64);
        for (int32_t gz = gz0; gz <= gz1; ++gz)
        {
            for (int32_t gx = gx0; gx <= gx1; ++gx)
            {
                const int32_t nodeIdx = m_CellToNode[static_cast<size_t>(gz) * static_cast<size_t>(m_GridW) + static_cast<size_t>(gx)];
                if (nodeIdx < 0 || !m_Nodes[static_cast<size_t>(nodeIdx)].walkable)
                    continue;
                const NavNode &node = m_Nodes[static_cast<size_t>(nodeIdx)];
                if (startComp >= 0 && node.componentId != startComp)
                    continue;
                const glm::vec3 &p = node.center;
                const float dx = p.x - center.x;
                const float dz = p.z - center.z;
                if (dx * dx + dz * dz <= rSq)
                    candidates.push_back(nodeIdx);
            }
        }

        if (candidates.empty())
            return false;

        uint32_t rVal = 0;
        if (rngState)
        {
            uint32_t s = (*rngState == 0) ? 0x9E3779B9u : *rngState;
            s ^= s << 13;
            s ^= s >> 17;
            s ^= s << 5;
            *rngState = s;
            rVal = s;
        }
        else
        {
            thread_local std::mt19937 s_Gen{ std::random_device{}() };
            rVal = s_Gen();
        }

        outPoint = m_Nodes[static_cast<size_t>(candidates[rVal % candidates.size()])].center;
        return true;
    }

    bool NavMesh::FindCoverPoint(
        const glm::vec3 &agentPos,
        const glm::vec3 &threatPos,
        float searchRadius,
        glm::vec3 &outCoverPos,
        const std::function<bool(const glm::vec3 &candidate, const glm::vec3 &threat)> &coverCheckerFn) const
    {
        if (m_Nodes.empty() || searchRadius <= 0.0f)
            return false;

        const float cellSize = std::max(0.1f, m_Settings.cellSize);
        const float rSq = searchRadius * searchRadius;
        const int32_t gx0 = std::clamp(static_cast<int32_t>(std::floor((agentPos.x - searchRadius - m_Settings.boundsMin.x) / cellSize)), 0, m_GridW - 1);
        const int32_t gx1 = std::clamp(static_cast<int32_t>(std::floor((agentPos.x + searchRadius - m_Settings.boundsMin.x) / cellSize)), 0, m_GridW - 1);
        const int32_t gz0 = std::clamp(static_cast<int32_t>(std::floor((agentPos.z - searchRadius - m_Settings.boundsMin.z) / cellSize)), 0, m_GridH - 1);
        const int32_t gz1 = std::clamp(static_cast<int32_t>(std::floor((agentPos.z + searchRadius - m_Settings.boundsMin.z) / cellSize)), 0, m_GridH - 1);

        bool found = false;
        float bestScore = -std::numeric_limits<float>::infinity();
        glm::vec3 bestPos(0.0f);
        glm::vec3 hitPos(0.0f);

        const int32_t startNode = FindNearestNode(agentPos, std::max(2.0f, searchRadius));
        const int32_t startComp = (startNode >= 0) ? m_Nodes[static_cast<size_t>(startNode)].componentId : -1;

        constexpr int32_t kCardinal[4][2] = { { 1, 0 }, { -1, 0 }, { 0, 1 }, { 0, -1 } };

        for (int32_t gz = gz0; gz <= gz1; ++gz)
        {
            for (int32_t gx = gx0; gx <= gx1; ++gx)
            {
                const int32_t nodeIdx = m_CellToNode[static_cast<size_t>(gz) * static_cast<size_t>(m_GridW) + static_cast<size_t>(gx)];
                if (nodeIdx < 0 || !m_Nodes[static_cast<size_t>(nodeIdx)].walkable)
                    continue;

                const NavNode &n = m_Nodes[static_cast<size_t>(nodeIdx)];
                if (startComp >= 0 && n.componentId != startComp)
                    continue;
                const float distAgentSq = (n.center.x - agentPos.x) * (n.center.x - agentPos.x) + (n.center.z - agentPos.z) * (n.center.z - agentPos.z);
                if (distAgentSq > rSq)
                    continue;

                const float distThreat = glm::length(glm::vec2(n.center.x - threatPos.x, n.center.z - threatPos.z));
                if (distThreat < 1.5f)
                    continue;

                // Favor cells directly hugging an unwalkable obstacle edge
                bool nearObstacle = false;
                for (const auto &d : kCardinal)
                {
                    const int32_t nx = n.gx + d[0];
                    const int32_t nz = n.gz + d[1];
                    if (nx < 0 || nx >= m_GridW || nz < 0 || nz >= m_GridH)
                        continue;
                    const int32_t nbIdx = m_CellToNode[static_cast<size_t>(nz) * static_cast<size_t>(m_GridW) + static_cast<size_t>(nx)];
                    if (nbIdx < 0 || !m_Nodes[static_cast<size_t>(nbIdx)].walkable)
                    {
                        nearObstacle = true;
                        break;
                    }
                }

                // When using a custom physics cover checker, only invoke it on edge-adjacent candidates first to stay cheap
                const bool inCover = coverCheckerFn
                    ? coverCheckerFn(n.center, threatPos)
                    : Raycast2D(n.center, threatPos, hitPos);
                if (!inCover)
                    continue;

                const float distAgent = std::sqrt(distAgentSq);
                const float hugBonus = nearObstacle ? 4.0f : 0.0f;
                const float score = hugBonus - distAgent * 0.65f + std::min(distThreat, 14.0f) * 0.35f;
                if (score > bestScore)
                {
                    bestScore = score;
                    bestPos = n.center;
                    found = true;
                }
            }
        }

        if (found)
            outCoverPos = bestPos;
        return found;
    }

    void NavMesh::DrawDebug(DebugRenderer &dbg, const glm::vec4 &color) const
    {
        const glm::vec4 blockedColor(1.0f, 0.25f, 0.2f, 0.9f);
        const float half = std::max(0.1f, m_Settings.cellSize) * 0.35f;
        for (size_t i = 0; i < m_Nodes.size(); ++i)
        {
            const NavNode &n = m_Nodes[i];
            const glm::vec3 pA = n.center + glm::vec3(0.0f, 0.05f, 0.0f);
            if (!n.walkable)
            {
                dbg.DrawLine(pA + glm::vec3(-half, 0.0f, -half), pA + glm::vec3(half, 0.0f, half), blockedColor);
                dbg.DrawLine(pA + glm::vec3(half, 0.0f, -half), pA + glm::vec3(-half, 0.0f, half), blockedColor);
                continue;
            }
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
