// Copyright (c) 2026 Evangelion Manuhutu
#pragma once
#ifndef IGN_AI_NAV_MESH_HPP
#define IGN_AI_NAV_MESH_HPP

#include "ignite/core/base.hpp"
#include "ignite/core/types.hpp"

#include <glm/glm.hpp>
#include <cstdint>
#include <functional>
#include <vector>

namespace ignite
{
    class DebugRenderer;
    class TerrainData;

    struct NavigationSettings
    {
        uint32_t defaultLayerMask = 0xFFFFFFFF;
        bool staticOnly = true;
        bool skipSensors = true;
        bool includeWithoutRigidbody = true;

        bool operator==(const NavigationSettings &other) const = default;
    };

    struct NavBuildSettings
    {
        float cellSize = 0.5f;
        float agentRadius = 0.4f;
        float agentHeight = 2.0f;
        float maxSlopeDegrees = 45.0f;
        float maxStepHeight = 0.5f;

        uint32_t layerMask = 0xFFFFFFFF;
        bool staticOnly = true;
        bool skipSensors = true;
        bool includeWithoutRigidbody = true;

        glm::vec3 boundsMin = glm::vec3(-50.0f, -10.0f, -50.0f);
        glm::vec3 boundsMax = glm::vec3(50.0f, 50.0f, 50.0f);
    };

    struct NavNode
    {
        glm::vec3 center = glm::vec3(0.0f);
        int32_t gx = 0;
        int32_t gz = 0;
        int32_t componentId = -1;
        bool walkable = false;
        std::vector<int32_t> neighbors;
        std::vector<float> neighborCosts;
    };

    struct NavDynamicObstacle
    {
        uint32_t id = 0;
        bool isCircle = false;
        glm::vec3 minBounds = glm::vec3(0.0f);
        glm::vec3 maxBounds = glm::vec3(0.0f);
        glm::vec3 center = glm::vec3(0.0f);
        float radius = 0.0f;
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

        // Tactical queries
        bool Raycast2D(const glm::vec3 &start, const glm::vec3 &end, glm::vec3 &outHitPos) const;
        bool FindRandomPointInRadius(const glm::vec3 &center, float radius, glm::vec3 &outPoint, uint32_t *rngState = nullptr) const;
        bool FindCoverPoint(
            const glm::vec3 &agentPos,
            const glm::vec3 &threatPos,
            float searchRadius,
            glm::vec3 &outCoverPos,
            const std::function<bool(const glm::vec3 &candidate, const glm::vec3 &threat)> &coverCheckerFn = nullptr) const;

        // Lightweight dynamic obstacle carving (updates local neighbor links without a full rebake)
        uint32_t AddDynamicObstacleAABB(const glm::vec3 &minBounds, const glm::vec3 &maxBounds);
        uint32_t AddDynamicObstacleCircle(const glm::vec3 &center, float radius);
        bool UpdateDynamicObstacleAABB(uint32_t id, const glm::vec3 &minBounds, const glm::vec3 &maxBounds);
        bool UpdateDynamicObstacleCircle(uint32_t id, const glm::vec3 &center, float radius);
        bool RemoveDynamicObstacle(uint32_t id);
        void ClearDynamicObstacles();
        uint64_t GetTopologyRevision() const { return m_TopologyRevision; }
        const std::vector<NavDynamicObstacle> &GetDynamicObstacles() const { return m_DynamicObstacles; }

        void DrawDebug(DebugRenderer &dbg, const glm::vec4 &color = glm::vec4(0.15f, 0.85f, 0.95f, 0.85f)) const;

    private:
        void FinalizeGridAndLinks(const std::vector<float> &cellHeights, const std::vector<uint8_t> &cellWalkable);
        void ApplyObstacleDelta(const NavDynamicObstacle &obs, int delta);
        void RebuildLinksInRegion(int32_t gx0, int32_t gz0, int32_t gx1, int32_t gz1);

        NavBuildSettings m_Settings;
        int32_t m_GridW = 0;
        int32_t m_GridH = 0;
        std::vector<int32_t> m_CellToNode;
        std::vector<NavNode> m_Nodes;
        std::vector<uint16_t> m_DynamicBlockCount;
        std::vector<NavDynamicObstacle> m_DynamicObstacles;
        uint32_t m_NextObstacleId = 1;
        uint64_t m_TopologyRevision = 1;
    };
}

#endif
