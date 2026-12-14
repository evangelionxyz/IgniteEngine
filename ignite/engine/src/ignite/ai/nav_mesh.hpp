// Copyright (c) 2026 Evangelion Manuhutu
#pragma once
#ifndef IGN_AI_NAV_MESH_HPP
#define IGN_AI_NAV_MESH_HPP

#include "ignite/core/base.hpp"
#include "ignite/core/types.hpp"

#include <glm/glm.hpp>
#include <cstdint>
#include <vector>

namespace ignite
{
    class DebugRenderer;
    class TerrainData;

    struct NavBuildSettings
    {
        float cellSize = 0.5f;
        float agentRadius = 0.4f;
        float agentHeight = 2.0f;
        float maxSlopeDegrees = 45.0f;
        float maxStepHeight = 0.5f;
        glm::vec3 boundsMin = glm::vec3(-50.0f, -10.0f, -50.0f);
        glm::vec3 boundsMax = glm::vec3(50.0f, 50.0f, 50.0f);
    };

    struct NavNode
    {
        glm::vec3 center = glm::vec3(0.0f);
        int32_t gx = 0;
        int32_t gz = 0;
        bool walkable = false;
        std::vector<int32_t> neighbors;
        std::vector<float> neighborCosts;
    };

    class IGN_API NavMesh
    {
    public:
        NavMesh() = default;
        ~NavMesh() = default;

        // Bake walkable navigation grid/graph from world-space triangle soup
        bool BuildFromGeometry(
            const std::vector<glm::vec3> &vertices,
            const std::vector<uint32_t> &indices,
            const NavBuildSettings &settings);

        // Bake directly from TerrainData heightfield
        bool BuildFromTerrain(
            const TerrainData &terrain,
            const glm::mat4 &worldMatrix,
            const NavBuildSettings &settings);

        void Clear();

        bool IsBuilt() const { return !m_Nodes.empty(); }
        size_t GetNodeCount() const { return m_Nodes.size(); }
        size_t GetEdgeCount() const;
        int32_t GetGridWidth() const { return m_GridW; }
        int32_t GetGridHeight() const { return m_GridH; }
        const std::vector<int32_t> &GetCellToNode() const { return m_CellToNode; }
        const std::vector<NavNode> &GetNodes() const { return m_Nodes; }
        const NavBuildSettings &GetSettings() const { return m_Settings; }

        int32_t FindNearestNode(const glm::vec3 &worldPos, float maxSearchRadius = 10.0f) const;
        bool SampleNearestPoint(const glm::vec3 &worldPos, glm::vec3 &outNearest, float maxSearchRadius = 10.0f) const;
        bool IsPointWalkable(const glm::vec3 &worldPos, float &outHeight) const;

        // A* pathfinding with line-of-sight string-pulling smoothing
        bool FindPath(const glm::vec3 &start, const glm::vec3 &goal, std::vector<glm::vec3> &outPath, bool smoothPath = true) const;

        // Grid line-of-sight check between two walkable nodes
        bool HasLineOfSight(int32_t nodeA, int32_t nodeB) const;

        void DrawDebug(DebugRenderer &dbg, const glm::vec4 &color = glm::vec4(0.15f, 0.85f, 0.95f, 0.85f)) const;

    private:
        void FinalizeGridAndLinks(const std::vector<float> &cellHeights, const std::vector<uint8_t> &cellWalkable);

        NavBuildSettings m_Settings;
        int32_t m_GridW = 0;
        int32_t m_GridH = 0;
        std::vector<int32_t> m_CellToNode;
        std::vector<NavNode> m_Nodes;
    };
}

#endif
